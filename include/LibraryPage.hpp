#pragma once
// LibraryPage -- s001. "All photos": the thumbnail grid, newest first.
//
// A header (title, what is shown, a folder chip when filtered), a toolbar
// (thumbnail size), then the grid. It reads a model::Library and owns no
// rules: the Shell decides which folder is shown and what selecting means,
// through the callbacks. Like WelcomePage.

#include "widgets/Widgets.hpp"
#include "model/Library.hpp"

#include <gtkmm/scale.h>

#include <functional>
#include <string>
#include <vector>

namespace photos {

class Thumbnail;

class LibraryPage : public widgets::Box {
public:
    explicit LibraryPage(std::string_view name);

    // Repaint from the library: every photo, or one folder's ("" = all).
    void show(const model::Library& lib, const std::string& folder);
    void set_step(int step);   // index into model::thumb_sizes()

    std::function<void()>                   on_clear_folder;   // the chip's x
    std::function<void(const std::string&)> on_selected;       // a photo id ("" = none)

    void say_selected(const model::Photo* p);   // the line under the title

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
    widgets::ScrolledWindow m_scroll;
    widgets::FlowBox        m_grid;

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

private:
    widgets::Box            m_header;
    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::ScrolledWindow m_scroll;
    widgets::FlowBox        m_grid;
    std::vector<std::string> m_paths;   // by child index
};

}  // namespace photos
