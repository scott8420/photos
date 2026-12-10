#pragma once
// InfoPanel -- s002. The right-side metadata drawer of All photos: what the
// selected photo(s) are, and the fields to change them.
//
// It PAINTS a model::meta::Summary and reports edits through callbacks; it
// owns no rules and writes nothing (CANON: pages paint what the model says).
// The Shell turns each callback into one verb (model/Metadata.hpp), which goes
// through the journal -- so every edit here is one Ctrl+Z.
//
// Every callback carries the ids the drawer was SHOWING when the edit was
// typed, not the selection at the moment it lands: an edit typed for photo A
// and committed by clicking photo B goes to A (flush() runs before a repaint).
//
// Text fields commit on Enter or on leaving the field. A field the selection
// disagrees on is blank with "Multiple values" as its hint; leaving it blank
// changes nothing, typing sets every selected photo.

#include "widgets/Widgets.hpp"
#include "model/Metadata.hpp"

#include <gtkmm/grid.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace photos {

class InfoPanel : public widgets::Box {
public:
    using Ids   = model::meta::Ids;
    using Field = model::meta::Field;

    explicit InfoPanel(std::string_view name);

    // Repaint for these photos (flushes a pending edit to the ones shown before).
    void show(const model::Library& lib, const Ids& ids);
    // Commit any field typed in but not yet committed (Enter / leaving it).
    void flush();

    std::function<void(const Ids&, Field, const std::string&)> on_field;
    std::function<void(const Ids&, int)>                       on_rating;
    std::function<void(const Ids&, const std::string&)>        on_add_tags;    // raw "a, b"
    std::function<void(const Ids&, const std::string&)>        on_remove_tag;
    std::function<void(const Ids&)>                            on_revert;
    std::function<void()>                                      on_close;

private:
    struct TextRow {
        Field                 field;
        Gtk::Entry*           entry = nullptr;   // all but the description
        bool                  dirty = false;     // typed since the last paint
    };

    void build_fields();
    void paint_preview(const model::Library& lib);
    void paint_stars();
    void paint_tags();
    void paint_facts();
    static void paint_grid(Gtk::Grid& g, const std::vector<std::pair<std::string, std::string>>& rows);
    void commit(TextRow& row);
    void commit_description();
    void set_rating(int n);

    widgets::Box            m_top;          // "Info" + close
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_body;         // everything that scrolls
    widgets::Box            m_preview;      // a Thumbnail or a FolderCover, rebuilt per paint
    widgets::Label          m_heading;
    widgets::Label          m_sub;
    widgets::Box            m_stars;
    std::array<Gtk::Button*, 5> m_star{};
    Gtk::Button*            m_reject = nullptr;   // s009
    widgets::Label          m_stars_note;
    widgets::Box            m_fields;       // the editable section
    std::vector<TextRow>    m_rows;
    widgets::TextView       m_desc;
    bool                    m_desc_dirty = false;
    widgets::FlowBox        m_tags;
    widgets::Entry          m_tag_entry;
    Gtk::Grid               m_facts;        // the file and its pixels
    Gtk::Grid               m_camera;       // s005: what the camera wrote
    Gtk::Label*             m_camera_head = nullptr;
    widgets::Button         m_revert;
    widgets::Label          m_empty;        // shown when nothing is selected
    widgets::Box            m_content;      // hidden when nothing is selected

    model::meta::Summary    m_sum;
    Ids                     m_ids;          // what the drawer is showing
    bool                    m_painting = false;
};

}  // namespace photos
