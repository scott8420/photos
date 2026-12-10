#include "DupesPage.hpp"
#include "Thumbnail.hpp"
#include "Log.hpp"

#include <gdkmm/pixbuf.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/stringlist.h>
#include <giomm/menu.h>
#include <giomm/simpleactiongroup.h>
#include <glibmm/miscutils.h>

#include <filesystem>
#include <fstream>
#include <sstream>

// DupesPage.cpp -- the Duplicates page. See the header.

namespace photos {

namespace du = model::dupes;

namespace {
struct How { const char* label; int distance; };
const How kHow[] = {{"Identical files only", 0}, {"Identical + near-identical", 4}, {"Also look-alikes", 10}};
}

std::string DupesPage::cache_path() {
    return (std::filesystem::path(Glib::get_user_cache_dir()) / "photos" / "hashes.tsv").string();
}

DupesPage::DupesPage(std::string_view name)
    : widgets::Box(name, Gtk::Orientation::VERTICAL, 0),
      m_header("dupes.header", Gtk::Orientation::VERTICAL, 4),
      m_title("dupes.title", "Duplicates"),
      m_sub("dupes.sub"),
      m_bar("dupes.bar", Gtk::Orientation::HORIZONTAL, 8),
      m_find("dupes.find"),
      m_trash_all("dupes.trash_all"),
      m_scroll("dupes.scroll") {
    m_header.add_css_class("lib-header");
    m_title.set_xalign(0.0f);
    m_title.add_css_class("hero-title");
    m_sub.set_xalign(0.0f);
    m_sub.add_css_class("hero-sub");
    m_sub.set_wrap(true);
    m_sub.set_text("Photos that are the same file, or the same picture saved twice. Nothing is deleted "
                   "without asking, and Ctrl+Z brings it back.");
    m_header.append(m_title);
    m_header.append(m_sub);
    append(m_header);

    m_bar.add_css_class("lib-toolbar");
    m_find.set_label("Find duplicates");
    m_find.add_css_class("suggested-action");
    m_find.signal_clicked().connect([this] { start(); });
    auto names = Gtk::StringList::create({});
    for (const auto& h : kHow) names->append(h.label);
    m_how.set_model(names);
    m_how.set_selected(1);
    m_how.add_css_class("filter");
    m_how.set_tooltip_text("How alike counts as a duplicate");
    m_how.property_selected().signal_changed().connect([this] {
        if (!m_ran || m_busy) return;
        m_keep.clear();
        m_groups = du::find(m_items, max_distance());
        show_groups();
    });
    m_trash_all.set_label("Move all extras to Trash…");
    m_trash_all.set_sensitive(false);
    m_trash_all.add_css_class("dupes-trash-all");
    m_trash_all.set_tooltip_text("Every group keeps its green one; all the others go to the Trash (asks first, Ctrl+Z undoes)");
    m_trash_all.signal_clicked().connect([this] { trash_all(); });

    // s021: right-click anywhere on the page: the same, plus Find again. One
    // popover owned by the page (never parented to a card that is rebuilt).
    auto group = Gio::SimpleActionGroup::create();
    m_trash_all_action = group->add_action("trash-all", [this] { trash_all(); });
    m_trash_all_action->set_enabled(false);
    group->add_action("find", [this] { start(); });
    insert_action_group("dupes", group);
    auto menu = Gio::Menu::create();
    menu->append("Move all extras to Trash…", "dupes.trash-all");
    menu->append("Find again", "dupes.find");
    m_menu.set_menu_model(menu);
    m_menu.set_has_arrow(false);
    m_menu.set_parent(*this);
    auto right = Gtk::GestureClick::create();
    right->set_button(GDK_BUTTON_SECONDARY);
    right->signal_pressed().connect([this](int, double x, double y) {
        if (m_busy || !m_ran) return;
        m_menu.set_pointing_to(Gdk::Rectangle(int(x), int(y), 1, 1));
        m_menu.popup();
    });
    add_controller(right);
    m_bar.append(m_find);
    m_bar.append(m_how);
    auto spring = Gtk::make_managed<Gtk::Box>();
    spring->set_hexpand(true);
    m_bar.append(*spring);
    m_bar.append(m_trash_all);
    append(m_bar);

    m_list.add_css_class("dupes-list");
    m_list.set_valign(Gtk::Align::START);
    m_scroll.set_child(m_list);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scroll.set_vexpand(true);
    append(m_scroll);

    m_progress.connect([this] {
        if (m_busy) m_find.set_label("Checking " + std::to_string(m_done.load()) + " of " + std::to_string(m_total) + "…");
    });
    m_finished.connect([this] { finish(); });
}

DupesPage::~DupesPage() {
    m_menu.unparent();
    if (m_worker.joinable()) {
        m_worker.request_stop();
        m_worker.join();
    }
}

std::vector<std::string> DupesPage::all_extras() const {
    std::vector<std::string> ex;
    for (std::size_t g = 0; g < m_groups.size(); ++g)
        for (const auto& id : m_groups[g].ids) if (id != keep_of(g)) ex.push_back(id);
    return ex;
}

void DupesPage::trash_all() {
    if (m_busy) return;
    const auto ex = all_extras();
    if (!ex.empty() && on_trash) on_trash(ex);
}

int DupesPage::max_distance() const {
    const auto i = m_how.get_selected();
    return i < std::size(kHow) ? kHow[i].distance : 4;
}

std::string DupesPage::keep_of(std::size_t g) const {
    if (auto it = m_keep.find(g); it != m_keep.end()) return it->second;
    return g < m_groups.size() ? m_groups[g].keep : std::string{};
}

void DupesPage::refresh(const model::Library& lib) {
    m_lib = &lib;
    if (!m_ran || m_busy) return;
    // Drop photos that are gone; a group of one is no longer a group.
    std::erase_if(m_items, [&](const du::Item& it) { return !lib.find(it.id); });
    m_groups = du::find(m_items, max_distance());
    m_keep.clear();
    show_groups();
}

void DupesPage::start() {
    if (m_busy || !m_lib) return;
    if (m_lib->source() == "Fixtures") {
        m_sub.set_text("The fixtures (PHOTOS_FIXTURES=1) have no files to compare.");
        return;
    }
    struct Job { std::string id, name, path; long long pixels; int rating; bool edited; };
    std::vector<Job> jobs;
    for (const auto& p : m_lib->photos())
        if (!p.path.empty())
            jobs.push_back({p.id, p.name, p.path, (long long)p.width * p.height, p.rating, !p.develop.identity()});
    {
        std::string text;
        std::ifstream in(cache_path());
        if (in) { std::stringstream ss; ss << in.rdbuf(); text = ss.str(); }
        m_cache = du::parse_cache(text);
    }
    m_total = int(jobs.size());
    m_done = 0;
    m_busy = true;
    m_find.set_sensitive(false);
    m_trash_all.set_sensitive(false);
    m_trash_all_action->set_enabled(false);
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::jthread([this, jobs = std::move(jobs)](std::stop_token st) {
        std::vector<du::Item> out;
        du::Cache cache;
        {
            std::lock_guard lk(m_mu);
            cache = m_cache;
        }
        for (const auto& j : jobs) {
            if (st.stop_requested()) return;
            du::Item it{j.id, j.name, 0, j.pixels, j.rating, j.edited, 0, std::nullopt};
            std::error_code ec;
            const auto size = (long long)std::filesystem::file_size(j.path, ec);
            const auto mtime = ec ? 0LL : (long long)std::filesystem::last_write_time(j.path, ec).time_since_epoch().count();
            if (!ec) {
                it.bytes = size;
                auto c = cache.find(j.path);
                if (c != cache.end() && c->second.size == size && c->second.mtime == mtime) {
                    it.exact = c->second.exact;
                    it.look = c->second.look;
                } else {
                    it.exact = du::file_hash(j.path).value_or(0);
                    try {
                        auto pb = Gdk::Pixbuf::create_from_file(j.path, 9, 8, false);
                        if (pb->get_width() == 9 && pb->get_height() == 8) {
                            std::uint8_t g[72];
                            const int n = pb->get_n_channels(), rs = pb->get_rowstride();
                            const guint8* px = pb->get_pixels();
                            for (int y = 0; y < 8; ++y)
                                for (int x = 0; x < 9; ++x) {
                                    const guint8* q = px + y * rs + x * n;
                                    g[y * 9 + x] = std::uint8_t((q[0] * 299 + q[1] * 587 + q[2] * 114) / 1000);
                                }
                            it.look = du::dhash(g);
                        }
                    } catch (...) {}
                    cache[j.path] = {size, mtime, it.exact, it.look};
                }
            }
            out.push_back(std::move(it));
            ++m_done;
            if (m_done % 8 == 0) m_progress.emit();
        }
        {
            std::lock_guard lk(m_mu);
            m_result = std::move(out);
            m_cache = std::move(cache);
        }
        m_finished.emit();
    });
}

void DupesPage::finish() {
    if (m_worker.joinable()) m_worker.join();
    {
        std::lock_guard lk(m_mu);
        m_items = std::move(m_result);
        // Keep the cache (only for files still there).
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(cache_path()).parent_path(), ec);
        std::ofstream(cache_path()) << du::cache_text(m_cache);
    }
    m_busy = false;
    m_ran = true;
    m_find.set_sensitive(true);
    m_find.set_label("Find again");
    m_keep.clear();
    if (m_lib) std::erase_if(m_items, [&](const du::Item& it) { return !m_lib->find(it.id); });
    m_groups = du::find(m_items, max_distance());
    show_groups();
    if (auto lg = log::get(log::Area::Io)) lg->info("dupes: {} photos, {} groups", m_items.size(), m_groups.size());
}

void DupesPage::show_groups() {
    while (auto* c = m_list.get_first_child()) m_list.remove(*c);
    std::map<std::string, long long> bytes;
    for (const auto& it : m_items) bytes[it.id] = it.bytes;
    std::size_t extras = 0;
    for (std::size_t g = 0; g < m_groups.size(); ++g) extras += m_groups[g].ids.size() - 1;
    m_trash_all.set_sensitive(extras > 0);
    m_trash_all_action->set_enabled(extras > 0);
    if (extras > 0) m_trash_all.add_css_class("destructive-action");
    else m_trash_all.remove_css_class("destructive-action");
    m_trash_all.set_label(extras ? "Move " + std::to_string(extras) + (extras == 1 ? " extra" : " extras") + " to Trash…"
                                 : std::string("Move all extras to Trash…"));
    m_sub.set_text(m_groups.empty() ? "No duplicates among " + std::to_string(m_items.size()) + " photos"
                                    : du::summary(m_groups, bytes) + "  ·  click a photo to keep it instead");
    if (!m_lib) return;
    for (std::size_t g = 0; g < m_groups.size(); ++g) {
        const auto& grp = m_groups[g];
        const auto keep = keep_of(g);
        auto card = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 8);
        card->add_css_class("card");
        card->add_css_class("dupe-card");
        auto head = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
        auto kind = Gtk::make_managed<Gtk::Label>(grp.identical ? "Identical files" : "Look alike");
        kind->add_css_class("card-title");
        auto count = Gtk::make_managed<Gtk::Label>(std::to_string(grp.ids.size()) + " photos");
        count->add_css_class("card-sub");
        count->set_hexpand(true);
        count->set_xalign(0.0f);
        auto compare = Gtk::make_managed<Gtk::Button>("Compare");
        compare->add_css_class("ghost");
        const auto ids = grp.ids;
        compare->signal_clicked().connect([this, ids] { if (on_compare) on_compare(ids); });
        auto trash = Gtk::make_managed<Gtk::Button>(grp.ids.size() == 2 ? "Move the extra to Trash…"
                                                                        : "Move the extras to Trash…");
        trash->add_css_class("destructive-action");
        trash->signal_clicked().connect([this, ids, keep] {
            std::vector<std::string> ex;
            for (const auto& id : ids) if (id != keep) ex.push_back(id);
            if (on_trash) on_trash(ex);
        });
        head->append(*kind);
        head->append(*count);
        head->append(*compare);
        head->append(*trash);
        card->append(*head);
        auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
        for (const auto& id : grp.ids) {
            const auto* p = m_lib->find(id);
            if (!p) continue;
            auto cell = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
            cell->add_css_class("dupe-cell");
            if (id == keep) cell->add_css_class("keep");
            auto t = Gtk::make_managed<Thumbnail>(*p, 150);
            t->set_tooltip_text(p->path);
            auto name = Gtk::make_managed<Gtk::Label>(p->name);
            name->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
            name->set_max_width_chars(18);
            name->add_css_class("dupe-name");
            const auto b = bytes.count(id) ? bytes[id] : 0;
            auto info = Gtk::make_managed<Gtk::Label>(std::to_string(p->width) + " × " + std::to_string(p->height) +
                                                      "  ·  " + du::human_bytes(b));
            info->add_css_class("card-sub");
            auto badge = Gtk::make_managed<Gtk::Label>(id == keep ? "Keep" : "Extra");
            badge->add_css_class(id == keep ? "dupe-keep" : "dupe-extra");
            badge->set_halign(Gtk::Align::START);
            cell->append(*t);
            cell->append(*name);
            cell->append(*info);
            cell->append(*badge);
            // Click: keep this one instead. Double-click: view it.
            auto click = Gtk::GestureClick::create();
            click->signal_released().connect([this, g, id](int n, double, double) {
                if (n == 2) { if (on_view) on_view(id); return; }
                m_keep[g] = id;
                Glib::signal_idle().connect_once([this] { show_groups(); });
            });
            cell->add_controller(click);
            row->append(*cell);
        }
        auto sc = Gtk::make_managed<Gtk::ScrolledWindow>();
        sc->set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::NEVER);
        sc->set_propagate_natural_height(true);
        sc->set_child(*row);
        card->append(*sc);
        m_list.append(*card);
    }
}

}  // namespace photos
