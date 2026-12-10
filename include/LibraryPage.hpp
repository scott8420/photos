#pragma once
// LibraryPage -- s001. "All photos": the thumbnail grid, newest first.
// s002: several photos can be selected (Ctrl / Shift + click, Ctrl+A), and
// the INFO DRAWER docks on the right of the grid: the selection's metadata,
// editable (InfoPanel; s018: the WINDOW owns it now -- see Shell). It is docked, not floated over the grid like the
// Cairn edge drawers -- you keep clicking photos while it is open, so it must
// not cover any; the grid reflows to the room left.
//
// A header (title, what is shown, a folder chip when filtered), a toolbar
// (thumbnail size), then the grid. It reads a model::Library and owns no
// rules: the Shell decides which folder is shown and what selecting means,
// through the callbacks. Like WelcomePage.

#include "widgets/Widgets.hpp"
#include "model/Library.hpp"
#include "model/Filter.hpp"

#include <gtkmm/dropdown.h>
#include <gtkmm/searchentry.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/popovermenu.h>
#include <giomm/menumodel.h>

#include <gtkmm/scale.h>
#include <gtkmm/popover.h>
#include <gtkmm/togglebutton.h>

#include <functional>
#include <string>
#include <vector>

namespace photos {

class Thumbnail;

class LibraryPage : public widgets::Box {
public:
    explicit LibraryPage(std::string_view name);
    ~LibraryPage() override;

    // Repaint from the library: every photo, or one folder's ("" = all).
    void show(const model::Library& lib, const std::string& folder);
    void set_step(int step);   // index into model::thumb_sizes()

    std::function<void()>                         on_clear_folder;   // the chip's x
    // s009 -- the filter bar (rating, tag). A view, not an edit: the page
    // keeps it and applies it in show(); the Shell hears it changed so the
    // selection can follow.
    std::function<void()>                         on_filter_changed;
    const model::Filter& filter() const { return m_filter; }
    void set_filter(const model::Filter& f);   // repaints from the last library shown
    // s014: Ctrl+F -- the search box takes the keys (its text is Filter::query).
    void focus_search();
    // s009: ratings changed (an edit, an undo): repaint the tiles' badges.
    void update_ratings(const model::Library& lib);
    std::function<void(const std::vector<std::string>&)> on_selected; // photo ids, grid order ({} = none)

    // s006 -- the viewer. A double-click / Enter on a tile opens it there; the
    // toolbar's View and Slideshow buttons open it on the selection (or the
    // first photo). The Shell owns the viewer; the page only asks.
    std::function<void(const std::string&, bool)> on_view;   // photo id, play
    // s011 -- right-click (or long-press) a photo: the Shell's menu (View,
    // Rate, Reject, Show in Files, Move to Trash). A photo outside the
    // selection is selected first, so the menu acts on what you see marked.
    void set_photo_menu(const Glib::RefPtr<Gio::MenuModel>& menu);
    // s012 -- an album: only its photos (by path), its name as the title and
    // the chip says "Album". "" = no album. Repaints from the last library.
    void set_album(const std::string& name, const std::vector<std::string>& paths);
    bool album_shown() const { return !m_album_name.empty(); }
    // Dragging tiles carries "photos:" + their ids, one per line.
    static constexpr const char* kDragPrefix = "photos:";
    const std::vector<std::string>& shown() const { return m_ids; }   // grid order

    void say_selected(const model::Library& lib, const std::vector<std::string>& ids);   // the line under the title
    void say(const std::string& text);   // s003: the same line, for "Looking for photos in ..."

    // Select exactly these (those shown); fires on_selected once.
    void select(const std::vector<std::string>& ids);
    std::vector<std::string> selected() const;


private:
    widgets::Box            m_header;
    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::Box            m_chip;
    widgets::Label          m_chip_label;
    widgets::Button         m_chip_clear;
    widgets::Box            m_toolbar;
    Gtk::Scale              m_zoom;
    widgets::Label          m_source;
    Gtk::SearchEntry        m_search;         // s014
    Gtk::DropDown           m_rating_dd;      // s009
    Gtk::DropDown           m_tag_dd;         // s009
    widgets::Button         m_filter_clear;   // s009
    Glib::RefPtr<Gtk::StringList> m_tag_list;
    std::vector<std::string> m_tag_values;    // by m_tag_dd position ("" = any)
    model::Filter           m_filter;
    std::string             m_album_name;              // s012
    std::vector<std::string> m_album_paths;            // sorted
    const model::Library*   m_lib = nullptr;  // the last one shown (the Shell's, lives as long)
    std::string             m_folder;
    bool                    m_filling = false;   // repainting the drop-downs: not a choice
    widgets::Button         m_view_button;    // s006
    Gtk::PopoverMenu        m_photo_menu;     // s011: parented to the page
    widgets::Button         m_slides_button;  // s006
    widgets::Box            m_main;          // grid | info drawer
    widgets::ScrolledWindow m_scroll;
    widgets::FlowBox        m_grid;
    bool                    m_quiet = false; // select() is repainting the selection

    std::vector<Thumbnail*>  m_thumbs;   // owned by the grid (managed)
    std::vector<std::string> m_ids;      // by child index
    int                      m_step = model::kDefaultThumbStep;
    std::string              m_summary;  // shown when nothing is selected
};

// FoldersPage -- s001. Every folder as a card: a cover mosaic of its newest
// photos, the name, how many, when. Clicking one asks the Shell to show it.
class FoldersPage : public widgets::Box {
public:
    explicit FoldersPage(std::string_view name);
    void show(const model::Library& lib);

    std::function<void(const std::string&)> on_open;   // a folder path

    // s007 -- the library folders: one chip per scanned folder (its photo
    // count, or "not found"), an x to stop scanning it, and Add folder.
    struct RootChip { std::string path, label; int count = 0; bool missing = false; };
    // s008: `hidden` -- folders hidden with a card's x, listed in a popover
    // where each one can be shown again.
    void show_roots(const std::vector<RootChip>& roots, const std::vector<RootChip>& hidden = {});
    void say(const std::string& text) { m_sub.set_text(text); }   // the line under the title
    std::function<void()>                   on_add_root;
    std::function<void(const std::string&)> on_remove_root;
    std::function<void(const std::string&)> on_hide;     // s008: a card's x
    std::function<void(const std::string&)> on_unhide;   // s008: "" = all

private:
    widgets::Box            m_header;
    widgets::Label          m_title;
    widgets::Label          m_sub;
    Gtk::Box                m_roots{Gtk::Orientation::HORIZONTAL, 6};   // the chips + the Add button
    Gtk::ScrolledWindow     m_roots_scroll;   // sideways, when there are many
    widgets::ScrolledWindow m_scroll;
    widgets::FlowBox        m_grid;
    std::vector<std::string> m_paths;   // by child index
    std::vector<std::string> m_root_paths;   // s008: which cards are library folders (right-click: Remove)
    // s008: a right-click menu on `on`: Open / Hide / Remove from library.
    void attach_menu(Gtk::Widget& on, const std::string& path, bool can_open, bool can_hide);
    void open_menu(Gtk::Widget& on, double x, double y, const std::string& path, bool can_open, bool can_hide);
    // ONE popover, parented to the page (unparented in ~FoldersPage): cards
    // come and go on every rescan, so none of them owns a popover.
    Gtk::Popover m_menu;
    Gtk::Box     m_menu_box{Gtk::Orientation::VERTICAL, 0};
public:
    ~FoldersPage() override;
};

// TimelinePage -- s014. Every photo by year and month, newest first: a year
// heading (click: that whole year) and a card per month -- a cover mosaic,
// the month, how many. Clicking one shows All photos for that month (the
// filter's `when`, cleared with the filter's x like the rest of it).
class TimelinePage : public widgets::Box {
public:
    explicit TimelinePage(std::string_view name);
    void show(const model::Library& lib);
    std::function<void(const std::string&)> on_open;   // "2024-06", "2024", "undated"

private:
    widgets::Box            m_header;
    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::ScrolledWindow m_scroll;
    Gtk::Box                m_years{Gtk::Orientation::VERTICAL, 18};
};

}  // namespace photos
