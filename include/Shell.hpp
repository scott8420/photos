#pragma once
#include "widgets/Widgets.hpp"
#include "model/Library.hpp"
#include "MapPage.hpp"
#include "CompareView.hpp"
#include "DupesPage.hpp"
#include "TransferDialogs.hpp" // s001: photos + folders, through PhotoSource
#include "model/Metadata.hpp" // s002: the info drawer's summary + edit verbs + journal
#include "model/Xmp.hpp"      // s005: edits written beside the photos as .xmp sidecars
#include "model/Look.hpp"    // s001: the sidebar as data (the look stone)
#include "model/Colour.hpp"   // s022: the window colours
#include <gtkmm/cssprovider.h>
#include "LibraryPage.hpp"
#include "InfoPanel.hpp"   // s018: the window's info drawer

#include <gtkmm/overlay.h>
#include <gtkmm/togglebutton.h>
#include "Viewer.hpp"
#include "model/Albums.hpp"   // s012
#include "model/FileOps.hpp"  // s013      // s006: the full-size viewer + slideshow

#include <gtkmm/applicationwindow.h>
#include <gtkmm/popovermenu.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>

#include "ThumbCache.hpp"         // s003: real thumbnails, off the UI thread
#include "model/FolderSource.hpp" // s003: the real PhotoSource
#include "model/LibraryFolders.hpp" // s007: the list of folders

#include <glibmm/dispatcher.h>
#include <functional>
#include <mutex>
#include <thread>
#include <memory>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// Shell -- the app window, AND the split-class exemplar.
//
// This class is split across multiple TUs by CATEGORY OF CODE, not by feature
// (CANON: "vocabulary first, file layout second" + "the header is the index").
// The split costs ~nothing while the parts are small; retrofitting it after a
// class grows to thousands of lines is a multi-session migration, so the
// structure is installed on day one. The header below IS the index -- every
// method carries a trailing `// category: ...` tag naming the file its body
// lives in. Read the tag, open that file.
//
// Vocabulary
// ----------
//   Zones    -- construction of named regions: the window frame, header,
//               sidebar+stack, the pattern pages, the menu model.
//               File: src/Shell_zones.cpp
//   Bindings -- what's wired to what: Gio actions, the window keys,
//               accelerators.  File: src/Shell_bindings.cpp
//   Handlers -- slot bodies (on_*): what a user action actually does.
//               File: src/Shell_handlers.cpp
//   Helpers  -- reusable sync/orchestration called from zones/bindings/handlers.
//               File: src/Shell_helpers.cpp
//   Glue     -- what stays in Shell.cpp: the ctor + build_ui() (the ordered
//               construct -> name/register -> bind pass).
//
// Finding things
// --------------
//   "Where is the window built?"        -> Shell_zones.cpp    (build_shell)
//   "Where is the coloured sidebar?"    -> Shell_zones.cpp    (build_nav) + on_nav
//   "Where do photos come from?"        -> Shell.cpp build_ui (m_library.load) + model/Library
//   "What does clicking a folder do?"   -> Shell_handlers.cpp (on_open_folder)
//   "Where are actions registered?"     -> Shell_bindings.cpp (bind_actions)
//   "What does 'Dump registry' do?"     -> Shell_handlers.cpp (on_dump_registry)
//   "Where does Ctrl+Z go?"             -> Shell_bindings.cpp (the window's undo keys)
//                                          + Shell_handlers.cpp (on_undo / on_redo:
//                                            the photos' journal)
//   "What does an edit in the info drawer do?" -> Shell_handlers.cpp (on_info_*)
//                                          -> model/Metadata.hpp (the verbs)
//   "What does double-clicking a photo do?" -> Shell_handlers.cpp (on_view_photo)
//                                          + Viewer.cpp (the viewer) + model/Viewer.hpp
//   "Where are metadata edits kept?"    -> Shell_helpers.cpp  (edits_file / save on change)
// ─────────────────────────────────────────────────────────────────────────────
namespace photos {

class AboutWindow;
class ColourWindow;
class ShortcutsDialog;

class Shell : public Gtk::ApplicationWindow {
public:
    Shell();
    ~Shell() override;

    void build_ui();                             // category: glue


private:
    // ── zones ──────────────────────────────────────────────────────────────
    void build_shell();                          // category: zone: window + sidebar + stack
    void build_pages();                          // category: zone: the pages (All photos + Folders)
    Glib::RefPtr<Gio::Menu> build_menu();        // category: zone: hamburger model
    void build_nav();                            // category: zone: s001 -- the look's sidebar, from model::look::photos_nav
    void build_library_pages();                  // category: zone: s001 -- All photos + Folders

    // ── bindings ───────────────────────────────────────────────────────────
    void bind_actions();                         // category: bindings: actions + the window keys

    // ── handlers ───────────────────────────────────────────────────────────
    // s001 -- the library.
    void on_nav(const std::string& id);          // category: handler: a sidebar row -> page + window tint
    void on_open_folder(const std::string& path);   // category: handler: a folder card -> All photos, filtered
    void on_clear_folder();
    void on_open_when(const std::string& key);
    void on_open_area(const model::geo::Pin& pin);   // category: handler: s015 -- a Map pin -> All photos near it
    void on_show_on_map();
    // s016 -- editing. The viewer's editor commits through on_develop; the
    // grid rotates / resets through the same verbs (model::meta, one step).
    void on_import();                                       // category: handler: s020 -- Ctrl+Shift+I: copy in from a card / phone / folder
    void on_export();                                       // category: handler: s020 -- Ctrl+Shift+E: write copies of the selection
    void on_compare();                                      // category: handler: s017 -- C / menu: 2-4 photos (or a burst) side by side
    void on_close_compare();                                // category: handler: s017 -- Esc in the compare view
    void on_edit_photo();                                   // category: handler: E / menu -> the viewer's editor
    void on_rotate_photos(const std::vector<std::string>& ids, int quarter_turns);   // category: handler: R / Shift+R / menu
    void on_reset_edit(const std::vector<std::string>& ids);   // category: handler: menu -> the original
    void on_save_copy(const std::string& id);               // category: handler: the edit as a new JPEG beside it
    void on_locate_klimt(std::function<void()> then = {});   // handler: s024 pick klimt, save its path
    void ask_locate_klimt(const std::string& heading, const std::string& detail, std::function<void()> then);   // helper: s024
    void on_edit_in_klimt(const std::string& id);           // category: handler: a copy, opened in Klimt                           // category: handler: s015 -- the photo menu: the map, on the photo   // category: handler: s014 -- a Timeline month / year -> All photos for it                      // category: handler: the folder chip's x -> every photo
    void on_photo_selected(const std::vector<std::string>& ids);  // category: handler: the grid's selection
    // s002 -- the info drawer. Each edit is ONE verb (model::meta), one step.
    // s006 -- the viewer. Viewing is not an edit: no journal step.
    void on_view_photo(const std::string& id, bool play);   // category: handler: Enter / double-click / View / Slideshow
    void on_close_viewer();                      // category: handler: Esc / the viewer's back button
    void on_viewer_fullscreen(bool on);          // category: handler: F11 / the viewer's button
    // s009 -- rating keys (grid and viewer): 1-5 rate, 0 clears, X rejects
    // (again: un-rejects). ONE verb: model::meta::set_rating, one step.
    void on_rate_key(const std::vector<std::string>& ids, int key_rating);   // category: handler
    bool rating_key(guint keyval, int& rating) const;   // category: helper: 0-5 / X -> rating (X = kRejected)
    // s011 -- delete = move to the desktop Trash, after "Move N photos to the
    // Trash?". Ctrl+Z takes them back out (a trash step sits between the
    // journal's steps, at the journal position it was made at).
    void on_trash_request(const std::vector<std::string>& ids);   // category: handler: Delete / the photo menu -> confirm
    void trash_photos(const std::vector<std::string>& ids, bool redo = false);   // category: helper: confirmed (or a redo): do it
    bool undo_trash();                                            // category: helper: the newest trash step, back
    bool redo_trash();                                            // category: helper: and again
    void on_show_in_files();                                      // category: handler: the photo menu
    Glib::RefPtr<Gio::Menu> build_photo_menu();                   // category: zone: the photo right-click menu
    void show_error(const std::string& heading, const std::string& detail);   // category: helper: s011, an AlertDialog
    // s012 -- albums. Each change is a verb (model::album), one step on the
    // album journal; Ctrl+Z walks one order across both journals and trash.
    void on_open_album(const std::string& id);                    // category: handler: a sidebar album row
    void on_new_album(const std::vector<std::string>& ids);       // category: handler: ask a name, make it (with these photos)
    void on_rename_album(const std::string& id);                  // category: handler: ask, rename
    void on_delete_album(const std::string& id);                  // category: handler: one step, undoable
    void on_add_to_album(const std::string& id, const std::vector<std::string>& photo_ids);   // category: handler
    void on_take_out_of_album(const std::vector<std::string>& photo_ids);                    // category: handler: the album shown
    void rebuild_album_nav();                                     // category: helper: the ALBUMS rows from m_albums
    void show_album_scope();                                      // category: helper: the page's album scope from m_album
    void ask_name(const std::string& title, const std::string& initial, const std::string& ok,
                  std::function<void(const std::string&)> done,
                  std::function<std::string(const std::string&)> preview = {},
                  const std::string& hint = {});                // category: helper: a small name dialog (s013: + live preview)
    // s013 -- move and rename. Each is a FILE step in the one undo order.
    void on_rename_request(const std::vector<std::string>& ids);  // category: handler: F2 / the menu: one name, or a pattern
    void on_move_to(const std::string& folder, const std::vector<std::string>& ids);   // category: handler
    void on_move_choose(const std::vector<std::string>& ids);     // category: handler: pick a folder, then move
    bool do_moves(const std::vector<model::files::Move>& moves, const std::string& label, bool record);   // category: helper
    bool undo_files();                                             // category: helper
    bool redo_files();                                             // category: helper
    std::string albums_file() const;                              // category: helper: the XDG path
    std::vector<std::string> paths_of(const std::vector<std::string>& photo_ids) const;   // category: helper
    void after_library_change(const std::vector<std::string>& select);   // category: helper: grid, folders, viewer
    void on_toggle_info();                       // category: handler: Ctrl+I / toolbar / the drawer's x
    // s003 -- the folder scan. Choosing the folder is a view of the disk, not
    // an edit (like Open, it is not a journal step): nothing to undo.
    void on_add_folder();                        // category: handler: s007 -- Ctrl+Shift+O / header / Folders page -> pick, add, scan
    void on_remove_folder(const std::string& path);  // category: handler: s007 -- a folder chip's x -> drop it, scan
    void on_hide_folder(const std::string& path);    // category: handler: s008 -- a folder card's x -> hide it, scan
    void on_unhide_folder(const std::string& path);  // category: handler: s008 -- show a hidden one again ("" = all)
    void save_folders();                             // category: helper: s007/s008 -- roots + hidden to the file
    void on_rescan();                            // category: handler: F5 -> scan the same folder again
    void start_scan();                           // category: helper: walk m_roots on a worker
    void show_roots();                           // category: helper: s007 -- repaint the folder chips
    void on_scan_done();                         // category: handler: the worker's result, on the UI thread
    void on_info_field(const std::vector<std::string>& ids, model::meta::Field f, const std::string& v);  // category: handler
    void on_info_rating(const std::vector<std::string>& ids, int n);                // category: handler
    void on_info_add_tags(const std::vector<std::string>& ids, const std::string& raw);  // category: handler
    void on_info_remove_tag(const std::vector<std::string>& ids, const std::string& tag); // category: handler
    void on_info_revert(const std::vector<std::string>& ids);                       // category: handler
    void on_dump_registry();                     // category: handler: print the live widget tree
    void on_colours();                           // handler: s022 the Colours window
    void on_about();                             // category: handler: open the About window (dialog-lifetime exemplar)
    void on_shortcuts();   // handler: open the keyboard reference (renders from model::shortcut_registry)
    // Undo / Redo -- the photos' journal (model/Undo.hpp, model/Metadata.hpp).
    void on_undo();                              // category: handler: Ctrl+Z / menu / button
    void on_redo();                              // category: handler: Ctrl+Shift+Z, Ctrl+Y / menu / button

    // ── helpers ────────────────────────────────────────────────────────────
    void update_undo_ui();                        // category: helper: Undo / Redo say what they would do, grey when nothing
    void show_page(const std::string& id);        // category: helper: select its sidebar row (or the stack page, plain shell)
    bool focus_is_text() const;                   // category: helper: the keyboard is in a text box (its own Ctrl+Z)
    // s002 -- the photos' metadata.
    void queue_photos_repaint();                  // category: helper: one repaint per idle, after the writes
    void repaint_photos();                        // category: helper: grid (if a date moved), drawer, subtitle
    std::string edits_file() const;               // category: helper: the XDG path of the edits file
    void sync_sidecars();
    // s018 -- the info drawer is the WINDOW's: beside every page and the viewer.
    std::vector<std::string> info_ids() const;    // category: helper: the viewer's photo, else the selection
    void repaint_info();                          // category: helper: the drawer shows info_ids()
    void apply_info_open();                       // category: helper: drawer + header button + edge tab from m_info_open                         // category: helper: s005 -- write the changed photos' .xmp
    std::string root_file() const;                // category: helper: s003 -- where the chosen folder is kept
    std::vector<std::string> first_roots() const; // category: helper: s007 -- kept list, else s003's one folder, else XDG Pictures

    // Titlebar: brand logo (start) + hamburger (end).
    widgets::Button     m_logo_button;   // frameless brand mark; opens About
    widgets::MenuButton m_menu_button;

    // s006: the window's child -- "main" (the body) or "viewer" (one photo,
    // the whole window).
    widgets::Stack        m_window_stack;
    // s018: the frame around it -- [ window stack (+ the edge tab) | info drawer ].
    widgets::Box          m_frame;          // horizontal
    widgets::Overlay      m_edge;           // the window stack, with the pull tab on its right edge
    Gtk::Button           m_info_tab;       // the pull tab: "Info", on the right edge while the drawer is shut
    Gtk::ToggleButton     m_info_header;    // the headerbar's Info button (win.toggle-info)
    widgets::Revealer     m_info_reveal;
    InfoPanel             m_info;
    // Body: sidebar | stack (each pattern is a stack page).
    widgets::Box          m_body;      // horizontal
    widgets::StackSidebar m_sidebar;   // the plain shell (PHOTOS_LOOK=0)
    widgets::Stack        m_stack;

    // s001 -- the look's sidebar: rows built from model::look::photos_nav(),
    // the page showing tints the whole window (.tint-<name>).
    widgets::Box                         m_nav_pane;   // vertical: brand + list
    widgets::ListBox                     m_nav;
    std::vector<model::look::NavEntry>    m_nav_entries; // by row index
    std::string                          m_tint;       // the page's own tint (sidebar data)
    std::string                          m_tint_class; // the class on the window now (s022: colours)
    // s022 -- the colours (model/Colour): each page its own, one tint, or custom.
    model::colour::Settings              m_colour;
    Glib::RefPtr<Gtk::CssProvider>       m_colour_css;
    void set_page_tint(const std::string& tint);   // helper: the page's tint, through the colours
    void apply_colour();                           // helper: window class + generated CSS
    static std::string colour_file();              // ~/.config/photos/colours.json

    // s001 -- the library. One source today (fixtures); the pages read the
    // Library, never the source.
    model::Library    m_library;
    // s002 -- the photos' journal: every metadata edit is a step. Declared
    // right after the store it holds a reference to.
    model::PhotoJournal       m_photo_journal{m_library};
    // s012 -- albums: the store, then its journal (declared after it).
    model::Albums             m_albums;
    model::AlbumJournal       m_album_journal{m_albums};
    std::string               m_album;           // the album All photos is showing ("" = none)
    std::string               m_albums_file;
    std::size_t               m_base_nav = 0;    // rows before the ALBUMS section
    bool                      m_nav_rebuilding = false;
    std::unique_ptr<Gtk::Window> m_name_dialog;
    Gtk::PopoverMenu          m_album_menu;      // right-click an album row
    // s012 -- ONE undo order across the photo journal, the album journal and
    // the trash steps: each new step pushes its kind; Ctrl+Z pops the newest.
    enum class Kind { Photos, Albums, Trash, Files };
    struct FileStep { std::vector<model::files::Move> moves; std::string label; };
    std::vector<FileStep>     m_file_undo, m_file_redo;   // s013
    std::vector<Kind>         m_done, m_undone;
    std::size_t               m_photo_kept = 0, m_album_kept = 0;
    std::vector<std::string>  m_photo_sel;       // selected photo ids, grid order
    bool                      m_photos_repaint_queued = false;
    bool                      m_info_open = false;
    std::string               m_edits_file;
    model::xmp::SidecarSync   m_sidecars;        // s005: what each photo's .xmp says
    Glib::RefPtr<Gio::SimpleAction> m_act_info;  // stateful: the toolbar toggle follows it
    std::string       m_folder;          // the folder All photos is showing ("" = all)
    LibraryPage       m_library_page;
    // s003 -- where the photos come from. m_fixtures: PHOTOS_FIXTURES=1 keeps
    // s001's made-up photos (screenshots, demos). The scan runs on m_scan; its
    // result waits in m_scan_* until m_scan_done brings it to the UI thread.
    // Order matters: m_scan is declared last so it stops + joins first.
    std::unique_ptr<ThumbCache> m_thumb_cache;
    bool              m_fixtures = false;
    std::vector<std::string> m_roots;      // s007: the library folders, scanned together
    std::vector<std::string> m_hidden;     // s008: folders hidden with a card's x
    std::string       m_root_file;
    unsigned          m_scan_gen = 0;
    std::mutex        m_scan_mu;
    std::vector<model::Photo> m_scan_photos;
    std::string       m_scan_what;
    unsigned          m_scan_got = 0;
    Glib::Dispatcher  m_scan_done;
    std::jthread      m_scan;
    FoldersPage       m_folders_page;
    TimelinePage      m_timeline_page;   // s014
    MapPage           m_map_page;        // s015
    CompareView       m_compare{"shell.compare"};   // s017
    DupesPage         m_dupes_page{"shell.dupes"};  // s019
    std::unique_ptr<ImportDialog> m_import;          // s020
    std::unique_ptr<ExportDialog> m_export;          // s020
    // s006 -- the viewer; whether IT made the window full screen (so leaving
    // the viewer undoes only its own full screen).
    Viewer            m_viewer;
    bool              m_viewer_fullscreened = false;
    // s011 -- the trash steps. Each holds the photos as they were (meta and
    // all), the files it moved (photo + sidecar) and the journal position it
    // was made at; Ctrl+Z restores the newest when the journal stands there.
    struct TrashStep {
        std::vector<model::Photo> photos;
        std::vector<std::string>  files;
    };
    std::vector<TrashStep> m_trash_undo, m_trash_redo;
    std::vector<Glib::RefPtr<Gio::FileMonitor>> m_klimt_watch;   // s016: copies open in Klimt
    bool                   m_confirming = false;

    Glib::RefPtr<Gio::Menu>         m_edit_menu;   // Undo / Redo items, re-labelled live
    Glib::RefPtr<Gio::SimpleAction> m_act_undo, m_act_redo;

    // The About window: a hide-on-close singleton, built lazily on first open.
    std::unique_ptr<AboutWindow>    m_about;
    std::unique_ptr<ColourWindow>   m_colours;   // s022
    std::unique_ptr<ShortcutsDialog> m_shortcuts;   // shortcut registry's GTK consumer (same lifetime stone)
};

}  // namespace photos
