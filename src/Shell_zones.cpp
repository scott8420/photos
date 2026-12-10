#include "Shell.hpp"
#include "Log.hpp"
#include "Look.hpp"
#include "model/Compare.hpp"

#include <gtkmm/headerbar.h>
#include <gtkmm/button.h>
#include <gtkmm/label.h>
#include <gtkmm/image.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturedrag.h>
#include <gtkmm/eventcontrollerfocus.h>

// Shell_zones.cpp -- ZONES. Construction of the named regions: the window frame
// and header, the sidebar+stack body, the pattern pages, and the menu model.

namespace photos {

void Shell::build_shell() {  // zone: window + sidebar + stack
    set_title("Photos");   // s002: update_title() owns it from here (model::window_title)
    set_default_size(1120, 740);

    auto header = Gtk::make_managed<Gtk::HeaderBar>();

    // Brand logo at the start: a frameless button whose icon is a symbolic
    // resource resolved from the compiled-in bundle (App registers it), so this
    // one button exercises the resource pipeline. Click opens the About window
    // (the dialog-lifetime exemplar).
    m_logo_button.set_icon_name("photos-logo-symbolic");
    m_logo_button.set_has_frame(false);
    m_logo_button.set_tooltip_text("About Photos");
    m_logo_button.set_action_name("win.about");
    header->pack_start(m_logo_button);

    // s003: where the photos come from, one click away.
    auto folder = Gtk::make_managed<Gtk::Button>();
    folder->set_name("shell.choose_folder");
    folder->set_icon_name("folder-open-symbolic");
    folder->set_tooltip_text("Add a folder to the library (Ctrl+Shift+O)");
    folder->set_action_name("win.add-folder");
    header->pack_start(*folder);

    m_menu_button.set_icon_name("open-menu-symbolic");
    m_menu_button.set_menu_model(build_menu());
    header->pack_end(m_menu_button);
    // s018: the info drawer's own button, always in the same place, on every
    // page and in the viewer. Bound to the stateful win.toggle-info, so it
    // shows pressed while the drawer is open.
    m_info_header.set_name("shell.info_button");
    m_info_header.set_icon_name("sidebar-show-right-symbolic");
    m_info_header.set_tooltip_text("Info: everything about the selected photos  (Ctrl+I)");
    m_info_header.set_action_name("win.toggle-info");
    header->pack_end(m_info_header);
    set_titlebar(*header);

    // StackSidebar drives the Stack: adding a page with a title makes a sidebar
    // row automatically. That IS the Stack/StackSidebar paradigm -- no manual
    // row wiring.
    m_sidebar.set_stack(m_stack);
    m_sidebar.set_size_request(160, -1);
    m_stack.set_hexpand(true);
    m_stack.set_vexpand(true);

    if (look::enabled()) {
        // s001: the look -- the coloured shell. The window carries .look (every
        // rule in look.css hangs off it) and the sidebar is built from data.
        add_css_class("look");
        m_colour = model::colour::load(colour_file());   // s022
        build_nav();
        m_body.append(m_nav_pane);
    } else {
        m_body.append(m_sidebar);
    }
    m_body.append(m_stack);
    // s006: the body and the viewer take turns being the whole window.
    m_window_stack.set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    m_window_stack.set_transition_duration(180);
    m_window_stack.add(m_body, "main");
    m_window_stack.add(m_viewer, "viewer");
    m_window_stack.add(m_compare, "compare");   // s017
    m_window_stack.set_visible_child("main");

    // s018: the window is [ the stack, with a pull tab on its right edge |
    // the info drawer ]. The drawer is docked, not floated: opening it makes
    // room, so no photo is ever under it. The tab shows while it is shut.
    m_window_stack.set_hexpand(true);
    // Only the page showing counts toward the window's width, so opening the
    // drawer beside a narrow page does not push the window wider because some
    // hidden page (the viewer's toolbar) is wide.
    m_window_stack.set_hhomogeneous(false);
    m_stack.set_hhomogeneous(false);
    m_edge.set_child(m_window_stack);
    m_edge.set_hexpand(true);
    m_info_tab.set_name("shell.info_tab");
    m_info_tab.add_css_class("info-tab");
    {
        auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
        auto arrow = Gtk::make_managed<Gtk::Image>();
        arrow->set_from_icon_name("pan-start-symbolic");
        auto word = Gtk::make_managed<Gtk::Label>("I\nn\nf\no");
        word->set_justify(Gtk::Justification::CENTER);
        word->add_css_class("info-tab-word");
        box->append(*arrow);
        box->append(*word);
        m_info_tab.set_child(*box);
    }
    m_info_tab.set_halign(Gtk::Align::END);
    // Low on the edge, not centred: the viewer's "next" button owns the middle.
    m_info_tab.set_valign(Gtk::Align::END);
    m_info_tab.set_margin_bottom(150);
    m_info_tab.set_tooltip_text("Info  (Ctrl+I)");
    m_info_tab.set_action_name("win.toggle-info");
    m_edge.add_overlay(m_info_tab);
    m_info_reveal.set_transition_type(Gtk::RevealerTransitionType::SLIDE_LEFT);
    m_info_reveal.set_transition_duration(200);
    m_info_reveal.set_child(m_info);
    m_info_reveal.set_reveal_child(false);
    // A closed revealer still asks for its child's width in GTK 4 (s002), so
    // it is hidden outright once the slide-out ends.
    m_info_reveal.set_visible(false);
    m_info_reveal.property_child_revealed().signal_changed().connect([this] {
        if (!m_info_reveal.get_child_revealed() && !m_info_reveal.get_reveal_child())
            m_info_reveal.set_visible(false);
    });
    // The viewer opening or closing changes what the drawer is about.
    m_window_stack.property_visible_child_name().signal_changed().connect([this] { repaint_info(); });
    m_frame.append(m_edge);
    m_frame.append(m_info_reveal);
    set_child(m_frame);
}

// ─────────────────────────────────────────────────────────────────────────────
// s001 -- the look's sidebar. Sections and items come from
// model::look::photos_nav() (linted by the selftest); a section is a row that
// cannot be selected. Selecting an item runs on_nav: the stack page AND the
// window's tint follow.
// ─────────────────────────────────────────────────────────────────────────────
void Shell::build_nav() {  // zone: the look's sidebar
    m_nav_pane.add_css_class("sidebar-pane");
    m_nav_pane.set_size_request(210, -1);

    auto brand = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    brand->add_css_class("sidebar-brand");
    auto logo = Gtk::make_managed<Gtk::Image>();
    logo->set_from_icon_name("io.github.scott8420.Photos");
    logo->set_pixel_size(28);
    auto word = Gtk::make_managed<Gtk::Label>("Photos");
    brand->append(*logo);
    brand->append(*word);
    m_nav_pane.append(*brand);

    m_nav_entries = model::look::photos_nav();
    m_nav.set_selection_mode(Gtk::SelectionMode::SINGLE);
    for (const auto& e : m_nav_entries) {
        auto row = Gtk::make_managed<Gtk::ListBoxRow>();
        if (e.section) {
            auto l = Gtk::make_managed<Gtk::Label>(e.title);
            l->set_xalign(0.0f);
            l->add_css_class("sidebar-section");
            row->set_child(*l);
            row->set_selectable(false);
            row->set_activatable(false);
            row->add_css_class("section-row");
        } else {
            auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
            auto icon = Gtk::make_managed<Gtk::Image>();
            icon->set_from_icon_name(e.icon);
            auto l = Gtk::make_managed<Gtk::Label>(e.title);
            l->set_xalign(0.0f);
            box->append(*icon);
            box->append(*l);
            row->set_child(*box);
            row->set_name("nav." + e.id);
        }
        m_nav.append(*row);
    }
    m_base_nav = m_nav_entries.size();   // s012: the ALBUMS rows follow
    m_album_menu.set_parent(m_nav);
    m_album_menu.set_has_arrow(false);
    rebuild_album_nav();
    m_nav.signal_row_selected().connect([this](Gtk::ListBoxRow* row) {
        if (!row) return;
        const int i = row->get_index();
        if (i >= 0 && i < int(m_nav_entries.size()) && !m_nav_entries[i].section)
            on_nav(m_nav_entries[i].id);
    });
    auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroll->set_vexpand(true);
    scroll->set_child(m_nav);
    m_nav_pane.append(*scroll);
}

// s001 -- the two library pages. They paint from m_library; the Shell owns
// which folder is showing and what a click means.
void Shell::build_pages() {  // zone: the pages (s010: Photos' own only)
    build_library_pages();
}

// s011: the photo right-click menu. Every item is a win.* action, so the
// keys shown beside them are the same facts the shortcuts window lists.
Glib::RefPtr<Gio::Menu> Shell::build_photo_menu() {  // zone
    auto menu = Gio::Menu::create();
    auto view = Gio::Menu::create();
    view->append("View", "win.view-selected");
    view->append("Slideshow from here", "win.slideshow-selected");
    view->append("Compare", "win.compare");   // s017
    menu->append_section(view);
    auto rate = Gio::Menu::create();
    auto stars = Gio::Menu::create();
    for (int n = 5; n >= 1; --n) {
        std::string label;
        for (int i = 0; i < n; ++i) label += "\u2605";
        stars->append(label, "win.rate(" + std::to_string(n) + ")");
    }
    stars->append("Clear rating", "win.rate(0)");
    rate->append_submenu("Rate", stars);
    rate->append("Reject  /  take back", "win.reject");
    menu->append_section(rate);
    // s016: editing -- the file itself is never changed.
    auto edit = Gio::Menu::create();
    edit->append("Edit\u2026", "win.edit-photo");
    edit->append("Rotate left", "win.rotate-left");
    edit->append("Rotate right", "win.rotate-right");
    edit->append("Reset edit", "win.reset-edit");
    edit->append("Save as a new photo\u2026", "win.save-copy");
    edit->append("Edit in Klimt\u2026", "win.edit-in-klimt");
    menu->append_section(edit);
    auto files = Gio::Menu::create();
    files->append("Rename\u2026", "win.rename-photos");   // s013
    auto move = Gio::Menu::create();
    int shown = 0;
    for (const auto& f : m_library.folders()) {
        if (++shown > 12) break;
        auto item = Gio::MenuItem::create(f.name, "");
        item->set_action_and_target("win.move-to", Glib::Variant<Glib::ustring>::create(f.path));
        move->append_item(item);
    }
    auto other = Gio::Menu::create();
    other->append("Other folder\u2026", "win.move-choose");
    move->append_section(other);
    files->append_submenu("Move to", move);
    files->append("Export\u2026", "win.export");   // s020
    files->append("Show in Files", "win.show-in-files");
    files->append("Show on map", "win.show-on-map");   // s015
    menu->append_section(files);
    // s012: albums -- add to one (or a new one); take out of the one shown.
    auto albums = Gio::Menu::create();
    auto to = Gio::Menu::create();
    for (const auto& [id, a] : m_albums.list()) {
        auto item = Gio::MenuItem::create(a.name, "");
        item->set_action_and_target("win.album-add", Glib::Variant<Glib::ustring>::create(id));
        to->append_item(item);
    }
    auto fresh = Gio::Menu::create();
    fresh->append("New album\u2026", "win.album-new-from-selection");
    to->append_section(fresh);
    albums->append_submenu("Add to album", to);
    if (!m_album.empty()) albums->append("Remove from this album", "win.album-take-out");
    menu->append_section(albums);
    auto del = Gio::Menu::create();
    del->append("Move to Trash\u2026", "win.trash-photos");
    menu->append_section(del);
    return menu;
}

void Shell::build_library_pages() {  // zone: All photos + Folders
    m_library_page.on_clear_folder = [this] { on_clear_folder(); };
    m_library_page.on_selected = [this](const std::vector<std::string>& ids) { on_photo_selected(ids); };
    // s002 -- the info drawer: each edit is a handler, each handler one verb.
    auto& info = m_info;   // s018: the window's drawer
    info.on_field      = [this](const auto& ids, auto f, const auto& v) { on_info_field(ids, f, v); };
    info.on_rating     = [this](const auto& ids, int n) { on_info_rating(ids, n); };
    info.on_add_tags   = [this](const auto& ids, const auto& raw) { on_info_add_tags(ids, raw); };
    info.on_remove_tag = [this](const auto& ids, const auto& t) { on_info_remove_tag(ids, t); };
    info.on_revert     = [this](const auto& ids) { on_info_revert(ids); };
    info.on_close      = [this] { if (m_info_open) on_toggle_info(); };
    m_folders_page.on_open = [this](const std::string& p) { on_open_folder(p); };
    m_folders_page.on_add_root = [this] { on_add_folder(); };                          // s007
    m_folders_page.on_remove_root = [this](const std::string& p) { on_remove_folder(p); };  // s007
    m_folders_page.on_hide   = [this](const std::string& p) { on_hide_folder(p); };         // s008
    m_folders_page.on_unhide = [this](const std::string& p) { on_unhide_folder(p); };       // s008
    m_timeline_page.on_open = [this](const std::string& k) { on_open_when(k); };            // s014
    m_map_page.on_open = [this](const model::geo::Pin& pin) { on_open_area(pin); };          // s015
    // s006 -- the viewer.
    m_library_page.on_view = [this](const std::string& id, bool play) { on_view_photo(id, play); };
    m_viewer.lookup = [this](const std::string& id) { return m_library.find(id); };
    m_viewer.on_close = [this] { on_close_viewer(); };
    // s019: duplicates -- the extras go through the Trash question.
    m_dupes_page.on_trash = [this](const std::vector<std::string>& ids) { on_trash_request(ids); };
    m_dupes_page.on_compare = [this](const std::vector<std::string>& ids) {
        auto four = ids;
        if (four.size() > std::size_t(model::compare::kMaxPanes)) four.resize(std::size_t(model::compare::kMaxPanes));
        m_compare.open(four);
        m_window_stack.set_visible_child("compare");
    };
    m_dupes_page.on_view = [this](const std::string& id) {
        m_viewer.open({id}, 0, false);
        m_window_stack.set_visible_child("viewer");
        m_viewer.grab_focus();
    };
    // s018: the drawer follows the photo the viewer shows.
    m_viewer.on_current = [this](const std::string&) { repaint_info(); };
    // s017: compare.
    m_compare.lookup = [this](const std::string& id) { return m_library.find(id); };
    m_compare.on_close = [this] { on_close_compare(); };
    m_compare.on_rate_key = [this](const std::string& id, guint k) {
        int n = 0;
        if (id.empty() || !rating_key(k, n)) return false;
        on_rate_key({id}, n);
        return true;
    };
    m_compare.on_keep_only = [this](const std::string& keep, const std::vector<std::string>& others) {
        model::meta::keep_only(m_photo_journal, m_library, keep, others);
        m_compare.refresh();
    };
    // s017: cull -- the viewer's tally line.
    m_viewer.describe_walk = [this](const std::vector<std::string>& ids) {
        return model::cull::describe(model::cull::tally(m_library, ids));
    };
    // s016: the editor.
    m_viewer.on_develop = [this](const std::string& id, const model::develop::Develop& d) {
        model::meta::set_develop(m_photo_journal, m_library, {id}, d);
    };
    m_viewer.on_rotate = [this](const std::string& id, int q) { on_rotate_photos({id}, q); };
    m_viewer.on_save_copy = [this](const std::string& id) { on_save_copy(id); };
    m_viewer.on_klimt = [this](const std::string& id) { on_edit_in_klimt(id); };
    // s011: Delete in the viewer -- the photo on screen, after the question.
    m_viewer.on_delete = [this] { if (!m_viewer.current().empty()) on_trash_request({m_viewer.current()}); };
    m_library_page.set_photo_menu(build_photo_menu());
    m_viewer.on_fullscreen = [this](bool on) { on_viewer_fullscreen(on); };
    // s009: rating from the viewer -- the photo on screen.
    m_viewer.on_rate_key = [this](guint keyval) {
        int n = 0;
        if (!rating_key(keyval, n) || m_viewer.current().empty()) return false;
        on_rate_key({m_viewer.current()}, n);
        return true;
    };
    m_library_page.on_filter_changed = [this] {
        if (auto lg = log::get(log::Area::Shell))
            lg->info("filter: {}", m_library_page.filter().active() ? m_library_page.filter().describe() : "none");
    };
    // The window manager can change it too (a keyboard shortcut of its own).
    property_fullscreened().signal_changed().connect([this] {
        m_viewer.set_fullscreen_shown(is_fullscreen());
        if (!is_fullscreen()) m_viewer_fullscreened = false;
    });
    m_library_page.show(m_library, m_folder);
    m_info.show(m_library, {});
    m_folders_page.show(m_library);
    m_stack.add(m_library_page, "library", "All photos");
    m_stack.add(m_folders_page, "folders", "Folders");
    m_timeline_page.show(m_library);   // s014
    m_map_page.show(m_library);        // s015
    m_dupes_page.refresh(m_library);  // s019
    m_stack.add(m_timeline_page, "timeline", "Timeline");
    m_stack.add(m_map_page, "map", "Map");   // s015
    m_stack.add(m_dupes_page, "dupes", "Duplicates");   // s019
}

Glib::RefPtr<Gio::Menu> Shell::build_menu() {  // zone: hamburger model
    auto menu = Gio::Menu::create();

    // s003: the photos' own section leads.
    auto photos = Gio::Menu::create();
    photos->append("Add folder\u2026", "win.add-folder");
    photos->append("Import\u2026", "win.import");                 // s020
    photos->append("Export selected\u2026", "win.export");       // s020
    photos->append("Rescan folders", "win.rescan");
    menu->append_section(photos);


    // s046: Undo / Redo, re-labelled live ("Undo Delete “Jade”") and greyed
    // when there is nothing to do -- update_undo_ui() owns this section.
    m_edit_menu = Gio::Menu::create();
    m_edit_menu->append("Undo", "win.undo");
    m_edit_menu->append("Redo", "win.redo");
    menu->append_section(m_edit_menu);


    auto diag = Gio::Menu::create();
    diag->append("Dump registry", "win.dump-registry");
    menu->append_section(diag);

    auto app = Gio::Menu::create();
    app->append("Colours…", "win.colours");
    app->append("Locate Klimt…", "win.locate-klimt");
    app->append("About Photos", "win.about");
    app->append("Quit", "win.quit");
    menu->append_section(app);
    return menu;
}

}  // namespace photos
