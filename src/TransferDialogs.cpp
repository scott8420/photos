#include "TransferDialogs.hpp"
#include "Develop.hpp"
#include "Log.hpp"
#include "model/FolderSource.hpp"

#include <giomm/volumemonitor.h>
#include <giomm/file.h>
#include <gtkmm/filedialog.h>
#include <gtkmm/filelauncher.h>
#include <gtkmm/stringlist.h>
#include <glibmm/datetime.h>
#include <glibmm/miscutils.h>

#include <cstdlib>
#include <filesystem>

// TransferDialogs.cpp -- import and export windows. See the header.

namespace photos {

namespace tr = model::transfer;
namespace fs = std::filesystem;

namespace {

Gtk::Label* heading(const char* text) {
    auto l = Gtk::make_managed<Gtk::Label>(text);
    l->set_xalign(0.0f);
    l->add_css_class("heading");
    return l;
}

Gtk::Box* row(Gtk::Widget& label, Gtk::Widget& control) {
    auto r = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
    label.set_hexpand(true);
    r->append(label);
    r->append(control);
    return r;
}

std::string today() { return Glib::DateTime::create_now_local().format("%Y-%m-%d"); }

}  // namespace

// ── import ──────────────────────────────────────────────────────────────────

ImportDialog::ImportDialog(Gtk::Window& parent, std::vector<std::string> roots, std::set<std::string> already,
                           std::string home)
    : m_roots(std::move(roots)), m_already(std::move(already)), m_home(std::move(home)) {
    set_title("Import photos");
    set_transient_for(parent);
    set_modal(true);
    set_default_size(560, -1);
    set_name("import.dialog");
    m_box.set_margin(18);
    set_child(m_box);

    // From: cards and phones (a mount with a DCIM folder), else a folder.
    m_box.append(*heading("From"));
    auto from_names = Gtk::StringList::create({});
    for (const auto& mount : Gio::VolumeMonitor::get()->get_mounts()) {
        auto root = mount->get_root();
        if (!root) continue;
        const auto path = root->get_path();
        if (path.empty()) continue;
        const auto dcim = fs::path(path) / "DCIM";
        std::error_code ec;
        if (!fs::is_directory(dcim, ec)) continue;
        m_sources.push_back(dcim.string());
        from_names->append(mount->get_name() + "  (camera / phone)");
    }
    // A folder named by PHOTOS_IMPORT_FROM is offered too (tests, or a card
    // reader that does not mount as a volume).
    if (const char* extra = std::getenv("PHOTOS_IMPORT_FROM"); extra && *extra) {
        m_sources.push_back(extra);
        from_names->append(model::tilde(extra, m_home));
    }
    if (m_sources.empty()) from_names->append("No camera or phone found — choose a folder");
    m_from.set_model(from_names);
    m_from.set_hexpand(true);
    m_from.set_sensitive(!m_sources.empty());
    m_from.property_selected().signal_changed().connect([this] {
        const auto i = m_from.get_selected();
        if (i < m_sources.size()) scan(m_sources[i]);
    });
    auto from_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    from_row->append(m_from);
    from_row->append(m_choose);
    m_box.append(*from_row);
    m_choose.signal_clicked().connect([this] {
        auto dlg = Gtk::FileDialog::create();
        dlg->set_title("Import from which folder?");
        dlg->select_folder(*this, [this, dlg](const Glib::RefPtr<Gio::AsyncResult>& r) {
            try {
                if (auto f = dlg->select_folder_finish(r)) scan(f->get_path());
            } catch (const Glib::Error&) {}
        });
    });
    m_found_label.set_xalign(0.0f);
    m_found_label.set_wrap(true);
    m_found_label.add_css_class("dim-label");
    m_found_label.set_text("Pick a camera card, a phone or a folder.");
    m_box.append(m_found_label);

    // To: a library folder, in folders by date.
    m_box.append(*heading("To"));
    auto to_names = Gtk::StringList::create({});
    for (const auto& r : m_roots) to_names->append(model::tilde(r, m_home));
    m_to.set_model(to_names);
    m_to.property_selected().signal_changed().connect([this] { replan(); });
    auto to_l = Gtk::make_managed<Gtk::Label>("Library folder");
    to_l->set_xalign(0.0f);
    m_box.append(*row(*to_l, m_to));
    auto lay_names = Gtk::StringList::create({});
    for (const auto& l : tr::layouts()) lay_names->append(l.label);
    m_layout.set_model(lay_names);
    m_layout.property_selected().signal_changed().connect([this] { replan(); });
    auto lay_l = Gtk::make_managed<Gtk::Label>("Sorted");
    lay_l->set_xalign(0.0f);
    m_box.append(*row(*lay_l, m_layout));

    m_box.append(m_bar);
    m_status.set_xalign(0.0f);
    m_status.set_wrap(true);
    m_box.append(m_status);
    auto buttons = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    buttons->set_halign(Gtk::Align::END);
    buttons->set_margin_top(6);
    m_go.add_css_class("suggested-action");
    m_go.set_sensitive(false);
    m_go.signal_clicked().connect([this] { start(); });
    m_cancel.signal_clicked().connect([this] {
        if (m_busy) { m_worker.request_stop(); m_status.set_text("Stopping…"); return; }
        close();
    });
    buttons->append(m_cancel);
    buttons->append(m_go);
    m_box.append(*buttons);

    m_scanned.connect([this] {
        {
            std::lock_guard lk(m_mu);
            m_found = std::move(m_found_next);
        }
        m_busy = false;
        replan();
    });
    m_progress.connect([this] {
        const int n = int(m_plan.copies.size());
        if (n) m_bar.set_fraction(double(m_done) / n);
        m_status.set_text("Copying " + std::to_string(m_done.load()) + " of " + std::to_string(n) + "…");
    });
    m_copied_all.connect([this] { finished(); });
    if (!m_sources.empty()) scan(m_sources.front());
}

ImportDialog::~ImportDialog() {
    if (m_worker.joinable()) { m_worker.request_stop(); m_worker.join(); }
}

void ImportDialog::scan(const std::string& source) {
    if (m_busy) return;
    m_source = source;
    m_busy = true;
    m_go.set_sensitive(false);
    m_found_label.set_text("Looking in " + model::tilde(source, m_home) + "…");
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::jthread([this, source](std::stop_token st) {
        auto found = tr::find_sources(source, st);
        {
            std::lock_guard lk(m_mu);
            m_found_next = std::move(found);
        }
        m_scanned.emit();
    });
}

void ImportDialog::replan() {
    if (m_busy || m_source.empty()) return;
    const auto ti = m_to.get_selected();
    const auto li = m_layout.get_selected();
    if (ti >= m_roots.size() || li >= tr::layouts().size()) {
        m_found_label.set_text("Add a library folder first (Folders → Add folder).");
        return;
    }
    m_plan = tr::plan_import(m_found, m_roots[ti], tr::layouts()[li].layout, today(), m_already,
                             model::files::on_disk);
    std::string t = std::to_string(m_found.size()) + (m_found.size() == 1 ? " photo" : " photos") + " in " +
                    model::tilde(m_source, m_home);
    if (!m_plan.skipped.empty()) t += "  ·  " + std::to_string(m_plan.skipped.size()) + " already in the library";
    t += "  ·  " + std::to_string(m_plan.copies.size()) + " to copy (" + model::pretty_size(std::uintmax_t(m_plan.bytes)) + ")";
    m_found_label.set_text(t);
    m_go.set_label(m_plan.copies.empty() ? std::string("Import") : "Import " + std::to_string(m_plan.copies.size()));
    m_go.set_sensitive(!m_plan.copies.empty());
}

void ImportDialog::start() {
    if (m_busy || m_plan.copies.empty()) return;
    m_busy = true;
    m_done = 0;
    m_copied = 0;
    m_errors.clear();
    m_go.set_sensitive(false);
    m_cancel.set_label("Stop");
    m_bar.set_fraction(0);
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::jthread([this, copies = m_plan.copies](std::stop_token st) {
        int ok = 0;
        std::string errors;
        for (const auto& c : copies) {
            if (st.stop_requested()) break;
            std::string why;
            if (tr::copy_file(c.from, c.to, &why)) ++ok;
            else if (errors.size() < 2000) errors += why + "\n";
            ++m_done;
            m_progress.emit();
        }
        {
            std::lock_guard lk(m_mu);
            m_copied = ok;
            m_errors = errors;
        }
        m_copied_all.emit();
    });
}

void ImportDialog::finished() {
    if (m_worker.joinable()) m_worker.join();
    m_busy = false;
    m_cancel.set_label("Close");
    m_bar.set_fraction(1);
    std::string t = "Imported " + std::to_string(m_copied) + (m_copied == 1 ? " photo." : " photos.") +
                    " The card is untouched.";
    if (!m_errors.empty()) t += "\nSome could not be copied:\n" + m_errors;
    m_status.set_text(t);
    if (auto lg = log::get(log::Area::Io)) lg->info("import: {} copied from {}", m_copied, m_source);
    const auto ti = m_to.get_selected();
    if (on_done && ti < m_roots.size()) on_done(m_roots[ti], m_copied);
    // What was just copied is in the library now.
    for (const auto& c : m_plan.copies) {
        std::error_code ec;
        const auto size = (long long)fs::file_size(c.from, ec);
        if (!ec) m_already.insert(tr::import_key(fs::path(c.from).filename().string(), size));
    }
    replan();
}

// ── export ──────────────────────────────────────────────────────────────────

namespace {
const char* kFormats[] = {"JPEG", "PNG", "Same kind as the photo"};
std::string side_label(int s) {
    if (s == 0) return "Full size";
    return std::to_string(s) + " px" + (s == 3840 ? "  (4K)" : s == 1080 ? "  (HD)" : "");
}
}  // namespace

ExportDialog::ExportDialog(Gtk::Window& parent, std::vector<model::Photo> photos, std::string default_folder)
    : m_photos(std::move(photos)), m_folder(std::move(default_folder)) {
    set_title(m_photos.size() == 1 ? "Export 1 photo" : "Export " + std::to_string(m_photos.size()) + " photos");
    set_transient_for(parent);
    set_modal(true);
    set_default_size(520, -1);
    set_name("export.dialog");
    m_box.set_margin(18);
    set_child(m_box);

    auto fmt = Gtk::StringList::create({});
    for (auto f : kFormats) fmt->append(f);
    m_format.set_model(fmt);
    auto fl = Gtk::make_managed<Gtk::Label>("Format");
    fl->set_xalign(0.0f);
    m_box.append(*row(*fl, m_format));
    auto sizes = Gtk::StringList::create({});
    for (int s : tr::long_sides()) sizes->append(side_label(s));
    m_size.set_model(sizes);
    auto sl = Gtk::make_managed<Gtk::Label>("Long side");
    sl->set_xalign(0.0f);
    m_box.append(*row(*sl, m_size));
    m_quality.set_range(50, 100);
    m_quality.set_increments(1, 5);
    m_quality.set_value(92);
    m_quality.set_digits(0);
    m_quality.set_draw_value(true);
    m_quality.set_size_request(220, -1);
    auto ql = Gtk::make_managed<Gtk::Label>("JPEG quality");
    ql->set_xalign(0.0f);
    m_box.append(*row(*ql, m_quality));
    m_format.property_selected().signal_changed().connect([this] { m_quality.set_sensitive(m_format.get_selected() != 1); });
    m_edits.set_active(true);
    m_box.append(m_edits);
    m_pattern.set_text("{name}");
    m_pattern.set_tooltip_text("{name} old name  {n} {nn} {nnn} number  {date} {time}  {folder}");
    auto pl = Gtk::make_managed<Gtk::Label>("Names");
    pl->set_xalign(0.0f);
    m_box.append(*row(*pl, m_pattern));
    auto wl = Gtk::make_managed<Gtk::Label>("Into");
    wl->set_xalign(0.0f);
    m_where.set_label(model::tilde(m_folder, Glib::get_home_dir()));
    m_where.signal_clicked().connect([this] {
        auto dlg = Gtk::FileDialog::create();
        dlg->set_title("Export into which folder?");
        std::error_code ec;
        if (fs::is_directory(m_folder, ec)) dlg->set_initial_folder(Gio::File::create_for_path(m_folder));
        dlg->select_folder(*this, [this, dlg](const Glib::RefPtr<Gio::AsyncResult>& r) {
            try {
                if (auto f = dlg->select_folder_finish(r)) {
                    m_folder = f->get_path();
                    m_where.set_label(model::tilde(m_folder, Glib::get_home_dir()));
                }
            } catch (const Glib::Error&) {}
        });
    });
    m_box.append(*row(*wl, m_where));
    auto note = Gtk::make_managed<Gtk::Label>("Copies carry no camera metadata, so no location leaves with them. "
                                              "The photos themselves are not changed.");
    note->set_xalign(0.0f);
    note->set_wrap(true);
    note->add_css_class("dim-label");
    m_box.append(*note);
    m_box.append(m_bar);
    m_status.set_xalign(0.0f);
    m_status.set_wrap(true);
    m_box.append(m_status);
    auto buttons = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    buttons->set_halign(Gtk::Align::END);
    buttons->set_margin_top(6);
    m_go.add_css_class("suggested-action");
    m_go.signal_clicked().connect([this] { start(); });
    m_cancel.signal_clicked().connect([this] {
        if (m_busy) { m_worker.request_stop(); m_status.set_text("Stopping…"); return; }
        close();
    });
    m_show.set_visible(false);
    m_show.signal_clicked().connect([this] {
        auto l = Gtk::FileLauncher::create(Gio::File::create_for_path(m_folder));
        l->launch(*this, [l](const Glib::RefPtr<Gio::AsyncResult>& r) { try { l->launch_finish(r); } catch (...) {} });
    });
    buttons->append(m_show);
    buttons->append(m_cancel);
    buttons->append(m_go);
    m_box.append(*buttons);
    m_progress.connect([this] {
        m_bar.set_fraction(double(m_done) / std::max<std::size_t>(1, m_photos.size()));
        m_status.set_text("Writing " + std::to_string(m_done.load()) + " of " + std::to_string(m_photos.size()) + "…");
    });
    m_all.connect([this] { finished(); });
}

ExportDialog::~ExportDialog() {
    if (m_worker.joinable()) { m_worker.request_stop(); m_worker.join(); }
}

tr::ExportOptions ExportDialog::options() const {
    tr::ExportOptions o;
    const auto f = m_format.get_selected();
    o.format = f == 1 ? tr::Format::Png : f == 2 ? tr::Format::Original : tr::Format::Jpeg;
    const auto s = m_size.get_selected();
    o.long_side = s < tr::long_sides().size() ? tr::long_sides()[s] : 0;
    o.quality = int(m_quality.get_value());
    o.apply_edits = m_edits.get_active();
    o.pattern = m_pattern.get_text();
    return o;
}

void ExportDialog::start() {
    if (m_busy) return;
    const auto o = options();
    std::vector<const model::Photo*> ps;
    for (const auto& p : m_photos) if (!p.path.empty()) ps.push_back(&p);
    std::error_code ec;
    fs::create_directories(m_folder, ec);
    if (ec) { m_status.set_text("Can't make " + m_folder + ": " + ec.message()); return; }
    const auto plan = tr::plan_export(ps, m_folder, o, model::files::on_disk);
    m_busy = true;
    m_done = 0;
    m_go.set_sensitive(false);
    m_show.set_visible(false);
    m_cancel.set_label("Stop");
    if (m_worker.joinable()) m_worker.join();
    std::vector<model::develop::Develop> edits;
    for (const auto* p : ps) edits.push_back(p->develop);
    m_worker = std::jthread([this, plan, o, edits](std::stop_token st) {
        int ok = 0;
        std::string errors;
        for (std::size_t i = 0; i < plan.size(); ++i) {
            if (st.stop_requested()) break;
            std::string why;
            auto s = dev::load_full(plan[i].from, &why);
            if (s && o.apply_edits && !edits[i].identity()) s = dev::render(s, edits[i]);
            if (s) {
                const auto [w, h] = tr::export_size(s->get_width(), s->get_height(), o.long_side);
                s = dev::scaled(s, w, h);
            }
            if (s && dev::save(s, plan[i].to, &why, o.quality)) ++ok;
            else if (errors.size() < 2000) errors += fs::path(plan[i].from).filename().string() + ": " + why + "\n";
            ++m_done;
            m_progress.emit();
        }
        {
            std::lock_guard lk(m_mu);
            m_written = ok;
            m_errors = errors;
        }
        m_all.emit();
    });
}

void ExportDialog::finished() {
    if (m_worker.joinable()) m_worker.join();
    m_busy = false;
    m_go.set_sensitive(true);
    m_cancel.set_label("Close");
    m_bar.set_fraction(1);
    std::string t = "Wrote " + std::to_string(m_written) + (m_written == 1 ? " photo" : " photos") + " to " +
                    model::tilde(m_folder, Glib::get_home_dir()) + ".";
    if (!m_errors.empty()) t += "\nSome could not be written:\n" + m_errors;
    m_status.set_text(t);
    m_show.set_visible(m_written > 0);
    if (auto lg = log::get(log::Area::Io)) lg->info("export: {} written to {}", m_written, m_folder);
}

}  // namespace photos
