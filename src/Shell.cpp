#include "Shell.hpp"
#include "AboutWindow.hpp"      // complete type for ~unique_ptr<AboutWindow> in ~Shell()
#include "ShortcutsDialog.hpp"  // ditto -- same singleton shape, same dtor requirement
#include "Log.hpp"

// Shell.cpp -- GLUE. The ctor and the ordered build_ui() pass live here; every
// other method body lives in a category file (see the index in Shell.hpp).

namespace photos {

Shell::Shell()
    : m_logo_button("shell.logo_button"),
      m_menu_button("shell.menu_button"),
      m_body("shell.body", Gtk::Orientation::HORIZONTAL),
      m_sidebar("shell.sidebar"),
      m_stack("shell.stack"),
      m_nav_pane("shell.nav_pane", Gtk::Orientation::VERTICAL, 0),
      m_nav("shell.nav"),
      m_library_page("shell.library"),
      m_folders_page("shell.folders"),
      m_recents_page("shell.recents_page", Gtk::Orientation::VERTICAL),
      m_recents_scroll("shell.recents_scroll"),
      m_recents_list("shell.recents_list"),
      m_doc_stack("shell.doc.stack"),
      m_welcome("shell.welcome", WelcomePage::Texts{}),
      m_doc_scroll("shell.doc.scroll"),
      m_doc_view("shell.doc.view"),
      m_undo_page("shell.undo.page", Gtk::Orientation::VERTICAL, 8),
      m_stone_list("shell.undo.list"),
      m_stone_name("shell.undo.name"),
      m_stone_size("shell.undo.size", Gtk::Orientation::HORIZONTAL),
      m_undo_button("shell.undo.undo"),
      m_redo_button("shell.undo.redo"),
      m_undo_said("shell.undo.said"),
      m_overlay("shell.drawers.overlay"),
      m_scrim("shell.drawers.scrim", Gtk::Orientation::VERTICAL),
      m_left_tab("shell.drawers.left_tab"),
      m_right_tab("shell.drawers.right_tab"),
      m_left_drawer("shell.drawers.left"),
      m_right_drawer("shell.drawers.right"),
      m_left_panel("shell.drawers.left_panel", Gtk::Orientation::VERTICAL, 8),
      m_right_panel("shell.drawers.right_panel", Gtk::Orientation::VERTICAL, 8),
      m_right_report("shell.drawers.right_report"),
      m_tile_page("shell.tile.page", Gtk::Orientation::VERTICAL, 8),
      m_tile_said("shell.tile.said"),
      m_tile_list("shell.tile.list") {
    set_name("shell.window");
}

Shell::~Shell() = default;

// The ordered pass Scott's Controller/MainWindow shape names: construct the
// shell, build the pages, bind actions + accelerators, load persisted state,
// paint. Each step is one call into a category file.
void Shell::build_ui() {
    // The recents file first: bind_actions loads the list from it. (s002 fix:
    // this line used to come AFTER bind_actions, so the load read "" and the
    // saved list never came back at startup -- found when the welcome page
    // showed no recents under Xvfb.) The UI resolves the XDG path -- the seam
    // -- and hands the core a plain string.
    m_recents_file = recents_file();

    // s001: the photos, through the seam. Fixtures today; the real source
    // implements model::PhotoSource and replaces this one line.
    m_library.load(model::FixtureSource{});

    build_shell();     // zone
    build_pages();     // zone
    bind_actions();    // bindings: also loads m_recents once the group exists

    // Paint every surface of the loaded list (submenu, page, welcome page).
    rebuild_recents_menu();
    rebuild_recents_page();

    // s002: Photos starts with no document -- the welcome page, the document
    // commands greyed, the plain title. (A seeded app that opens its last
    // document instead calls open_document here.)
    set_closed(true);

    // s001: Photos opens on its photos, not on the seed's Document page.
    show_page("library");

    if (auto lg = log::get(log::Area::Shell))
        lg->info("ready -- {} widget(s) registered", 0);  // dump-registry shows the real count
}

}  // namespace photos
