#include <cstdlib>
#include "Shell.hpp"
#include "Look.hpp"
#include "Log.hpp"

#include <gtkmm/label.h>
#include <gtkmm/alertdialog.h>
#include <gtkmm/droptarget.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/entry.h>
#include <gtkmm/button.h>
#include <gtkmm/image.h>
#include <gtkmm/listboxrow.h>
#include <gtkmm/box.h>
#include <gtkmm/editable.h>
#include <gtkmm/textview.h>
#include <glibmm/main.h>
#include <giomm/menuitem.h>
#include <glibmm/miscutils.h>
#include <glibmm/variant.h>

#include <gtkmm/alertdialog.h>
#include <gtkmm/filedialog.h>
#include <giomm/asyncresult.h>
#include <giomm/file.h>

#include <filesystem>

// Shell_helpers.cpp -- HELPERS. Reusable orchestration called from zones,
// bindings, and handlers: the photos' repaint, the edits file, the scan.

namespace photos {

std::string Shell::edits_file() const {  // helper: XDG path (UI-side resolution)
    // PHOTOS_EDITS overrides it (the sandbox's screenshots use a scratch file).
    if (const char* e = std::getenv("PHOTOS_EDITS"); e && *e) return e;
    return (std::filesystem::path(Glib::get_user_data_dir()) / "photos" / "metadata.json").string();
}

// s005: write the .xmp of every photo whose values changed since its sidecar
// was last read or written. Another app's sidecar is left alone (the edit is
// still in metadata.json); a photo with no file (fixtures) has none.
void Shell::sync_sidecars() {  // helper
    for (const auto& d : m_sidecars.sync(m_library)) {
        if (d.result == model::xmp::SidecarSync::Result::Unchanged) continue;
        if (auto lg = log::get(log::Area::Io))
            lg->info("xmp: {} -- {}", d.id, model::xmp::result_name(d.result));
    }
}

// s018 -- the info drawer belongs to the window. In the viewer it is about the
// photo shown; everywhere else about the selection in All photos (which the
// Folders, Timeline and Map pages keep while you look around).
std::vector<std::string> Shell::info_ids() const {  // helper
    auto& ws = const_cast<widgets::Stack&>(m_window_stack);
    if (ws.get_visible_child_name() == "viewer" && !m_viewer.current().empty())
        return {m_viewer.current()};
    return m_photo_sel;
}

void Shell::repaint_info() {  // helper
    m_info.show(m_library, info_ids());
}

void Shell::apply_info_open() {  // helper: drawer + header button + edge tab
    if (m_info_open) m_info_reveal.set_visible(true);
    m_info_reveal.set_reveal_child(m_info_open);
    m_info_tab.set_visible(!m_info_open);   // the drawer's own x closes it
}

// One repaint per idle, after the verb's writes (a verb on 12 photos writes 12
// times). The grid is rebuilt only when a date moved a photo; otherwise only
// the drawer and the subtitle repaint, and the grid keeps its scroll.
void Shell::queue_photos_repaint() {  // helper
    if (m_photos_repaint_queued) return;
    m_photos_repaint_queued = true;
    Glib::signal_idle().connect_once([this]() {
        m_photos_repaint_queued = false;
        repaint_photos();
    });
}

void Shell::repaint_photos() {  // helper
    if (m_library.take_reordered()) {
        m_library_page.show(m_library, m_folder);
        m_folders_page.show(m_library);
        m_timeline_page.show(m_library);   // s014
        m_map_page.show(m_library);        // s015
        m_dupes_page.refresh(m_library);  // s019
    } else if (m_library_page.filter().active()) {
        // s009: an edit can move a photo in or out of the filter.
        m_library_page.show(m_library, m_folder);
    }
    m_library_page.update_ratings(m_library);   // s009: the tiles' badges
    if (m_viewer.is_open()) m_viewer.refresh();  // s009: its caption (stars)
    if (m_compare.is_open()) m_compare.refresh();   // s017
    // Select what the model says (after an undo: what the step hands back).
    // select() fires on_selected once, which repaints the drawer.
    if (m_library_page.selected() != m_photo_sel) {
        m_library_page.select(m_photo_sel);
    } else {
        m_library_page.say_selected(m_library, m_photo_sel);
        repaint_info();
    }
}

// s009: the rating keys -- 0-5 (top row or keypad) and X.
bool Shell::rating_key(guint k, int& rating) const {  // helper
    if (k >= GDK_KEY_0 && k <= GDK_KEY_5)       { rating = int(k - GDK_KEY_0); return true; }
    if (k >= GDK_KEY_KP_0 && k <= GDK_KEY_KP_5) { rating = int(k - GDK_KEY_KP_0); return true; }
    if (k == GDK_KEY_x || k == GDK_KEY_X)       { rating = model::meta::kRejected; return true; }
    return false;
}

// Is the keyboard in something that types? Then Ctrl+Z is that box's own,
// whether or not it had anything to undo.
bool Shell::focus_is_text() const {  // helper
    for (const Gtk::Widget* w = get_focus(); w; w = w->get_parent())
        if (dynamic_cast<const Gtk::TextView*>(w) || dynamic_cast<const Gtk::Editable*>(w)) return true;
    return false;
}

// s001: one way to change page, so the look's sidebar row and the window tint
// can never disagree with the stack. The plain shell's StackSidebar follows
// the stack by itself.
void Shell::show_page(const std::string& id) {  // helper
    if (look::enabled()) {
        for (std::size_t i = 0; i < m_nav_entries.size(); ++i) {
            if (m_nav_entries[i].section || m_nav_entries[i].id != id) continue;
            if (auto* row = m_nav.get_row_at_index(int(i))) {
                if (row->is_selected()) on_nav(id);   // already selected: no signal, repaint anyway
                else m_nav.select_row(*row);
            }
            return;
        }
    }
    m_stack.set_visible_child(id);
}

}  // namespace photos

// ── s003 -- the folder scan ──────────────────────────────────────────────────

namespace photos {

std::string Shell::root_file() const {  // helper: XDG path (UI-side resolution)
    return (std::filesystem::path(Glib::get_user_config_dir()) / "photos" / "library-folders")
        .string();
}

std::vector<std::string> Shell::first_roots() const {  // helper
    // The kept list (s007); else s003's one chosen folder; else XDG Pictures;
    // else home. A kept list is used as is, even empty, even with a folder
    // that is missing today (an unplugged drive comes back).
    if (auto kept = model::load_roots(m_root_file)) return *kept;
    const auto s003 = (std::filesystem::path(m_root_file).parent_path() / "library-folder").string();
    if (auto old = model::load_root(s003); !old.empty()) return {old};
    std::error_code ec;
    auto pics = Glib::get_user_special_dir(Glib::UserDirectory::PICTURES);
    if (!pics.empty() && std::filesystem::is_directory(pics, ec)) return {pics};
    return {Glib::get_home_dir()};
}

void Shell::start_scan() {  // helper: walk m_roots on a worker
    const unsigned gen = ++m_scan_gen;
    m_scan = {};   // a scan still running is told to stop, and joined
    const std::string home = Glib::get_home_dir();
    const auto roots = m_roots;
    const auto hidden = m_hidden;
    if (auto lg = log::get(log::Area::Io)) lg->info("scan: {} folder(s) (#{})", roots.size(), gen);
    if (!roots.empty())
        m_library_page.say("Looking for photos in " + model::FoldersSource(roots, {}, home).describe() + "…");
    m_scan = std::jthread([this, roots, hidden, home, gen](std::stop_token st) {
        model::FoldersSource src(roots, {.stop = st}, home);
        auto found = src.photos();
        model::drop_hidden(found, hidden);   // s008
        if (st.stop_requested()) return;
        {
            std::lock_guard lk(m_scan_mu);
            m_scan_photos = std::move(found);
            m_scan_what = src.describe();
            m_scan_got = gen;
        }
        m_scan_done.emit();
    });
}

void Shell::show_roots() {  // helper: the Folders page's chips, from m_roots + the library
    std::vector<FoldersPage::RootChip> chips;
    const std::string home = Glib::get_home_dir();
    std::error_code ec;
    for (const auto& r : m_roots)
        chips.push_back({r, model::tilde(r, home), model::count_within(m_library.photos(), r),
                         !std::filesystem::is_directory(r, ec)});
    std::vector<FoldersPage::RootChip> hidden;   // s008
    for (const auto& h : m_hidden) hidden.push_back({h, model::tilde(h, home), 0, false});
    m_folders_page.show_roots(chips, hidden);
}

void Shell::save_folders() {  // helper: roots + hidden, one file
    if (!model::save_roots(m_root_file, m_roots, m_hidden))
        if (auto lg = log::get(log::Area::Io)) lg->warn("scan: could not keep the folders in '{}'", m_root_file);
}

}  // namespace photos

namespace photos {

// ── s012: albums ────────────────────────────────────────────────────────────
std::string Shell::albums_file() const {  // helper: XDG path; PHOTOS_ALBUMS overrides (sandbox)
    if (const char* e = std::getenv("PHOTOS_ALBUMS"); e && *e) return e;
    return (std::filesystem::path(Glib::get_user_data_dir()) / "photos" / "albums.json").string();
}

std::vector<std::string> Shell::paths_of(const std::vector<std::string>& ids) const {  // helper
    std::vector<std::string> out;
    for (const auto& id : ids)
        if (const auto* p = m_library.find(id); p && !p->path.empty()) out.push_back(p->path);
    return out;
}

void Shell::show_album_scope() {  // helper
    const auto* a = m_album.empty() ? nullptr : m_albums.find(m_album);
    if (!a) m_album.clear();
    m_library_page.set_album(a ? a->name : std::string{}, a ? a->paths : std::vector<std::string>{});
    m_library_page.set_photo_menu(build_photo_menu());   // "Remove from this album" comes and goes
    if (m_viewer.is_open()) m_viewer.library_changed(m_library_page.shown());
}

// The ALBUMS rows: a section, one row per album (name + count), "New album".
// Rebuilt whole on every album change; the selected row is put back.
void Shell::rebuild_album_nav() {  // helper
    if (m_base_nav == 0) return;   // the plain shell (PHOTOS_LOOK=0) has no nav
    m_nav_rebuilding = true;
    while (auto* r = m_nav.get_row_at_index(int(m_base_nav))) m_nav.remove(*r);
    m_nav_entries.resize(m_base_nav);
    m_nav_entries.push_back({true, "", "", "ALBUMS", ""});
    for (const auto& [id, a] : m_albums.list())
        m_nav_entries.push_back({false, "album:" + id, "user-bookmarks-symbolic", a.name, "sky"});
    m_nav_entries.push_back({false, "album-new", "list-add-symbolic", "New album", "sky"});

    for (std::size_t i = m_base_nav; i < m_nav_entries.size(); ++i) {
        const auto& e = m_nav_entries[i];
        auto row = Gtk::make_managed<Gtk::ListBoxRow>();
        if (e.section) {
            auto l = Gtk::make_managed<Gtk::Label>(e.title);
            l->set_xalign(0.0f);
            l->add_css_class("sidebar-section");
            row->set_child(*l);
            row->set_selectable(false);
            row->set_activatable(false);
            row->add_css_class("section-row");
            m_nav.append(*row);
            continue;
        }
        auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        auto icon = Gtk::make_managed<Gtk::Image>();
        icon->set_from_icon_name(e.icon);
        auto l = Gtk::make_managed<Gtk::Label>(e.title);
        l->set_xalign(0.0f);
        l->set_hexpand(true);
        l->set_ellipsize(Pango::EllipsizeMode::END);
        box->append(*icon);
        box->append(*l);
        row->set_child(*box);
        row->set_name("nav." + e.id);
        if (e.id == "album-new") {
            row->add_css_class("nav-new");
            row->set_selectable(false);   // it asks, it does not stay picked
        } else {
            const std::string id = e.id.substr(6);
            const auto* a = m_albums.find(id);
            auto n = Gtk::make_managed<Gtk::Label>(std::to_string(a ? a->paths.size() : 0));
            n->add_css_class("nav-count");
            box->append(*n);
            // Drop photos on it.
            auto drop = Gtk::DropTarget::create(Glib::Value<Glib::ustring>::value_type(), Gdk::DragAction::COPY);
            drop->signal_drop().connect([this, id](const Glib::ValueBase& v, double, double) {
                if (!G_VALUE_HOLDS_STRING(v.gobj())) return false;
                const std::string text = g_value_get_string(v.gobj()) ? g_value_get_string(v.gobj()) : "";
                const std::string prefix = LibraryPage::kDragPrefix;
                if (text.rfind(prefix, 0) != 0) return false;
                std::vector<std::string> ids;
                std::size_t at = prefix.size();
                while (at < text.size()) {   // the ids, one per line after the prefix
                    const auto nl = text.find('\n', at);
                    const auto one = text.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
                    if (!one.empty()) ids.push_back(one);
                    if (nl == std::string::npos) break;
                    at = nl + 1;
                }
                on_add_to_album(id, ids);
                return true;
            }, false);
            drop->signal_enter().connect([row](double, double) { row->add_css_class("drop-here"); return Gdk::DragAction::COPY; }, false);
            drop->signal_leave().connect([row] { row->remove_css_class("drop-here"); });
            row->add_controller(drop);
            // Right-click: Rename / Delete album.
            auto right = Gtk::GestureClick::create();
            right->set_button(GDK_BUTTON_SECONDARY);
            right->signal_pressed().connect([this, id, row](int, double x, double y) {
                auto menu = Gio::Menu::create();
                auto rn = Gio::MenuItem::create("Rename\u2026", "");
                rn->set_action_and_target("win.album-rename", Glib::Variant<Glib::ustring>::create(id));
                menu->append_item(rn);
                auto del = Gio::MenuItem::create("Delete album (the photos stay)", "");
                del->set_action_and_target("win.album-delete", Glib::Variant<Glib::ustring>::create(id));
                menu->append_item(del);
                m_album_menu.set_menu_model(menu);
                double px = 0, py = 0;
                row->translate_coordinates(m_nav, x, y, px, py);
                m_album_menu.set_pointing_to(Gdk::Rectangle(int(px), int(py), 1, 1));
                m_album_menu.popup();
            });
            row->add_controller(right);
        }
        m_nav.append(*row);
    }
    // Put the selection back: the album shown, else what the stack shows.
    const std::string want = !m_album.empty() ? "album:" + m_album : std::string(m_stack.get_visible_child_name());
    for (std::size_t i = 0; i < m_nav_entries.size(); ++i)
        if (!m_nav_entries[i].section && m_nav_entries[i].id == want)
            if (auto* r = m_nav.get_row_at_index(int(i))) m_nav.select_row(*r);
    m_nav_rebuilding = false;
}

// A small modal: a title, an entry, Cancel / `ok`. Enter = ok. Empty = ok greyed.
void Shell::ask_name(const std::string& title, const std::string& initial, const std::string& ok,
                     std::function<void(const std::string&)> done,
                     std::function<std::string(const std::string&)> preview,
                     const std::string& hint) {  // helper
    auto win = std::make_unique<Gtk::Window>();
    win->set_title(title);
    win->set_transient_for(*this);
    win->set_modal(true);
    win->set_resizable(false);
    win->set_default_size(360, -1);
    win->add_css_class("name-dialog");
    auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 12);
    box->set_margin(18);
    auto head = Gtk::make_managed<Gtk::Label>(title);
    head->add_css_class("title-2");
    head->set_xalign(0.0f);
    auto entry = Gtk::make_managed<Gtk::Entry>();
    entry->set_text(initial);
    entry->set_activates_default(true);
    auto buttons = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    buttons->set_halign(Gtk::Align::END);
    auto cancel = Gtk::make_managed<Gtk::Button>("Cancel");
    auto go = Gtk::make_managed<Gtk::Button>(ok);
    go->add_css_class("suggested-action");
    buttons->append(*cancel);
    buttons->append(*go);
    box->append(*head);
    box->append(*entry);
    if (!hint.empty()) {   // s013: what the pattern can say
        auto h = Gtk::make_managed<Gtk::Label>(hint);
        h->set_xalign(0.0f);
        h->set_wrap(true);
        h->add_css_class("dim-label");
        box->append(*h);
    }
    if (preview) {         // s013: what it will make
        auto pv = Gtk::make_managed<Gtk::Label>(preview(initial));
        pv->set_xalign(0.0f);
        pv->add_css_class("name-preview");
        pv->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
        box->append(*pv);
        entry->signal_changed().connect([pv, entry, preview] { pv->set_text(preview(entry->get_text())); });
    }
    box->append(*buttons);
    win->set_child(*box);
    win->set_default_widget(*go);
    auto* w = win.get();
    auto finish = [this, w, entry, done](bool yes) {
        const std::string text = entry->get_text();
        w->hide();
        if (yes && !text.empty() && done) done(text);
        Glib::signal_idle().connect_once([this, w] { if (m_name_dialog.get() == w) m_name_dialog.reset(); });
    };
    cancel->signal_clicked().connect([finish] { finish(false); });
    go->signal_clicked().connect([finish] { finish(true); });
    entry->signal_changed().connect([go, entry] { go->set_sensitive(!entry->get_text().empty()); });
    win->signal_close_request().connect([finish] { finish(false); return true; }, false);
    m_name_dialog = std::move(win);
    m_name_dialog->present();
    entry->grab_focus();
    entry->select_region(0, -1);
}

void Shell::show_error(const std::string& heading, const std::string& detail) {  // helper
    auto dlg = Gtk::AlertDialog::create(heading);
    dlg->set_detail(detail);
    dlg->set_modal(true);
    dlg->show(*this);
    if (auto lg = log::get(log::Area::Shell)) lg->warn("{} -- {}", heading, detail);
}

void Shell::update_undo_ui() {  // helper: Undo / Redo say what they would do, grey when nothing
    // s012: the newest of the one undo order decides the label.
    auto trash_label = [](const std::vector<TrashStep>& v) {
        if (v.empty()) return std::string("Move to Trash");
        const auto n = v.back().photos.size();
        return n == 1 ? std::string("Move to Trash") : "Move " + std::to_string(n) + " photos to Trash";
    };
    auto label = [&](const std::vector<Kind>& order, bool undo) -> std::string {
        if (order.empty()) return {};
        switch (order.back()) {
        case Kind::Trash:  return trash_label(undo ? m_trash_undo : m_trash_redo);
        case Kind::Files: {
            const auto& v = undo ? m_file_undo : m_file_redo;
            return v.empty() ? std::string{} : v.back().label;
        }
        case Kind::Albums: return undo ? m_album_journal.undo_label() : m_album_journal.redo_label();
        case Kind::Photos: return undo ? m_photo_journal.undo_label() : m_photo_journal.redo_label();
        }
        return {};
    };
    if (m_act_undo) m_act_undo->set_enabled(!m_done.empty());
    if (m_act_redo) m_act_redo->set_enabled(!m_undone.empty());
    const std::string u = label(m_done, true);
    const std::string r = label(m_undone, false);
    if (m_edit_menu) {
        m_edit_menu->remove_all();
        m_edit_menu->append(u.empty() ? "Undo" : "Undo " + u, "win.undo");
        m_edit_menu->append(r.empty() ? "Redo" : "Redo " + r, "win.redo");
    }
}

}  // namespace photos
