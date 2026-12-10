#include "Shell.hpp"
#include "AboutWindow.hpp"
#include "ColourWindow.hpp"      // complete type for ~unique_ptr<AboutWindow> in ~Shell()
#include "ShortcutsDialog.hpp"  // ditto -- same singleton shape, same dtor requirement
#include "Log.hpp"

#include <cstdlib>

// Shell.cpp -- GLUE. The ctor and the ordered build_ui() pass live here; every
// other method body lives in a category file (see the index in Shell.hpp).

namespace photos {

Shell::Shell()
    : m_logo_button("shell.logo_button"),
      m_menu_button("shell.menu_button"),
      m_window_stack("shell.window_stack"),
      m_frame("shell.frame", Gtk::Orientation::HORIZONTAL, 0),
      m_edge("shell.edge"),
      m_info_reveal("shell.info_reveal"),
      m_info("shell.info"),
      m_body("shell.body", Gtk::Orientation::HORIZONTAL),
      m_sidebar("shell.sidebar"),
      m_stack("shell.stack"),
      m_nav_pane("shell.nav_pane", Gtk::Orientation::VERTICAL, 0),
      m_nav("shell.nav"),
      m_library_page("shell.library"),
      m_folders_page("shell.folders"),
      m_timeline_page("shell.timeline"),
      m_map_page("shell.map"),
      m_viewer("shell.viewer") {
    set_name("shell.window");
}

Shell::~Shell() { m_album_menu.unparent(); }   // s012: parented to the nav

// The ordered pass Scott's Controller/MainWindow shape names: construct the
// shell, build the pages, bind actions + accelerators, load persisted state,
// paint. Each step is one call into a category file.
void Shell::build_ui() {
    // s003: the photos, through the seam. The real source is a folder scan,
    // started on a worker once the pages exist (below); until it lands the
    // library is empty and All photos says what it is looking at.
    // PHOTOS_FIXTURES=1 keeps s001's made-up photos instead.
    m_thumb_cache = std::make_unique<ThumbCache>();
    m_root_file = root_file();
    if (const char* f = std::getenv("PHOTOS_FIXTURES"); f && std::string(f) == "1") {
        m_fixtures = true;
        m_library.load(model::FixtureSource{});
    }
    m_scan_done.connect(sigc::mem_fun(*this, &Shell::on_scan_done));
    // s002: the metadata edits kept from earlier runs (not a step: loading).
    m_edits_file = edits_file();
    {
        m_sidecars.reset(m_library);   // s005: before the kept edits, so they get written
        const int n = model::meta::load_edits(m_library, m_edits_file);
        if (auto lg = log::get(log::Area::Shell))
            lg->info("metadata: {} edited photo(s) from '{}'", n, m_edits_file);
    }

    // s012: the albums (not a step: loading).
    m_albums_file = albums_file();
    m_albums.load(m_albums_file);

    build_shell();     // zone
    build_pages();     // zone
    bind_actions();    // bindings

    if (!m_fixtures) {   // s003; s007: a list of folders
        m_roots = first_roots();
        m_hidden = model::load_hidden(m_root_file);   // s008
        start_scan();
    }
    show_roots();

    // s001: Photos opens on its photos.
    show_page("library");

    if (auto lg = log::get(log::Area::Shell))
        lg->info("ready -- {} widget(s) registered", 0);  // dump-registry shows the real count
}

}  // namespace photos
