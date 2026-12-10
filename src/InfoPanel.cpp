#include "InfoPanel.hpp"
#include "Thumbnail.hpp"

#include <gtkmm/eventcontrollerfocus.h>
#include <gtkmm/flowboxchild.h>
#include <gtkmm/frame.h>

#include <algorithm>

// InfoPanel.cpp -- the metadata drawer. Paints a Summary; every edit leaves
// through a callback carrying the ids it was typed for.

namespace photos {

namespace {

constexpr int kPreview = 296;   // the drawer is 340 wide; the preview fills it

Gtk::Label* section(const char* text) {
    auto l = Gtk::make_managed<Gtk::Label>(text);
    l->set_xalign(0.0f);
    l->add_css_class("info-section");
    return l;
}

Gtk::Label* caption(const char* text) {
    auto l = Gtk::make_managed<Gtk::Label>(text);
    l->set_xalign(0.0f);
    l->add_css_class("info-caption");
    return l;
}

const char* hint(model::meta::Field f) {
    using F = model::meta::Field;
    switch (f) {
        case F::Title:       return "Add a title";
        case F::Description: return "";
        case F::Taken:       return "YYYY-MM-DD HH:MM";
        case F::Place:       return "Where was it taken?";
        case F::Author:      return "Who took it?";
        case F::Copyright:   return "\u00A9 2026 You, or a licence";
    }
    return "";
}

const char* caption_of(model::meta::Field f) {
    using F = model::meta::Field;
    switch (f) {
        case F::Title:       return "Title";
        case F::Description: return "Description";
        case F::Taken:       return "Date taken";
        case F::Place:       return "Place";
        case F::Author:      return "Author";
        case F::Copyright:   return "Copyright";
    }
    return "";
}

}  // namespace

InfoPanel::InfoPanel(std::string_view name)
    : widgets::Box(name, Gtk::Orientation::VERTICAL, 0),
      m_top("info.top", Gtk::Orientation::HORIZONTAL, 8),
      m_scroll("info.scroll"),
      m_body("info.body", Gtk::Orientation::VERTICAL, 10),
      m_preview("info.preview", Gtk::Orientation::VERTICAL, 0),
      m_heading("info.heading"),
      m_sub("info.sub"),
      m_stars("info.stars", Gtk::Orientation::HORIZONTAL, 2),
      m_stars_note("info.stars_note"),
      m_fields("info.fields", Gtk::Orientation::VERTICAL, 4),
      m_desc("info.description"),
      m_tags("info.tags"),
      m_tag_entry("info.tag_entry"),
      m_revert("info.revert"),
      m_empty("info.empty"),
      m_content("info.content", Gtk::Orientation::VERTICAL, 10) {
    add_css_class("info-panel");
    set_size_request(340, -1);
    set_hexpand(false);

    // The top row: what this is, and a way out.
    {
        auto title = Gtk::make_managed<Gtk::Label>("Info");
        title->add_css_class("info-title");
        title->set_xalign(0.0f);
        title->set_hexpand(true);
        auto close = Gtk::make_managed<Gtk::Button>();
        close->set_icon_name("window-close-symbolic");
        close->set_has_frame(false);
        close->set_tooltip_text("Close the info drawer  (Ctrl+I)");
        close->signal_clicked().connect([this] { if (on_close) on_close(); });
        m_top.add_css_class("info-top");
        m_top.append(*title);
        m_top.append(*close);
        append(m_top);
    }

    m_empty.set_text("Select a photo in All photos, or open one in the viewer, to see "
                     "everything about it: size, depth, camera, place, tags.\n\n"
                     "Ctrl+click or Shift+click to select several -- "
                     "an edit here then changes them all.");
    m_empty.set_wrap(true);
    m_empty.set_max_width_chars(1);   // wrap to the drawer, never widen it
    m_empty.set_xalign(0.0f);
    m_empty.add_css_class("info-empty");

    m_preview.set_halign(Gtk::Align::CENTER);
    m_preview.add_css_class("info-preview");
    m_heading.set_xalign(0.0f);
    m_heading.set_wrap(true);
    m_heading.set_wrap_mode(Pango::WrapMode::WORD_CHAR);
    m_heading.set_max_width_chars(1);
    m_heading.add_css_class("info-heading");
    m_sub.set_xalign(0.0f);
    m_sub.set_wrap(true);
    m_sub.set_max_width_chars(1);
    m_sub.add_css_class("info-sub");

    // Rating: five stars. Click one to rate; click the current one to clear.
    m_stars.add_css_class("info-stars");
    for (int i = 0; i < 5; ++i) {
        auto b = Gtk::make_managed<Gtk::Button>();
        b->set_has_frame(false);
        b->add_css_class("star");
        b->set_tooltip_text(std::to_string(i + 1) + (i == 0 ? " star" : " stars"));
        b->signal_clicked().connect([this, i] { set_rating(i + 1); });
        m_star[std::size_t(i)] = b;
        m_stars.append(*b);
    }
    // s009: reject -- XMP's rating -1. Click again to take it back.
    m_reject = Gtk::make_managed<Gtk::Button>();
    m_reject->set_has_frame(false);
    m_reject->add_css_class("star");
    m_reject->add_css_class("reject");
    m_reject->set_label("\u2715");
    m_reject->set_tooltip_text("Reject  (X)");
    m_reject->set_margin_start(6);
    m_reject->signal_clicked().connect([this] { set_rating(model::meta::kRejected); });
    m_stars.append(*m_reject);
    m_stars_note.add_css_class("info-caption");
    m_stars_note.set_margin_start(8);
    m_stars.append(m_stars_note);

    build_fields();

    // Tags: a chip per tag; a tag on only some of the selection is dimmed,
    // says how many, and offers + to put it on all.
    m_tags.set_selection_mode(Gtk::SelectionMode::NONE);
    m_tags.set_max_children_per_line(12);
    m_tags.set_row_spacing(4);
    m_tags.set_column_spacing(4);
    m_tags.add_css_class("info-tags");
    m_tag_entry.set_placeholder_text("Add tags, comma separated");
    m_tag_entry.signal_activate().connect([this] {
        const std::string raw = m_tag_entry.get_text();
        if (raw.empty() || m_ids.empty()) return;
        m_tag_entry.set_text("");
        if (on_add_tags) on_add_tags(m_ids, raw);
    });

    for (auto* g : {&m_facts, &m_camera}) {
        g->set_column_spacing(12);
        g->set_row_spacing(4);
        g->add_css_class("info-facts");
    }

    m_revert.set_label("Revert to original");
    m_revert.add_css_class("ghost");
    m_revert.add_css_class("small");
    m_revert.set_halign(Gtk::Align::START);
    m_revert.set_tooltip_text("Put back what the photo had before any edit (undoable)");
    m_revert.signal_clicked().connect([this] {
        flush();
        if (!m_ids.empty() && on_revert) on_revert(m_ids);
    });

    m_content.append(m_preview);
    m_content.append(m_heading);
    m_content.append(m_sub);
    m_content.append(m_stars);
    m_content.append(*section("DETAILS"));
    m_content.append(m_fields);
    m_content.append(*section("TAGS"));
    m_content.append(m_tags);
    m_content.append(m_tag_entry);
    m_content.append(*section("FILE & PIXELS"));
    m_content.append(m_facts);
    {   // s005: why size and depth have no fields
        auto note = Gtk::make_managed<Gtk::Label>(
            "Pixel size and bit depth belong to the pixels: they change by resizing or "
            "converting the photo, never by an edit here.");
        note->set_wrap(true);
        note->set_max_width_chars(1);
        note->set_xalign(0.0f);
        note->add_css_class("info-caption");
        m_content.append(*note);
    }
    m_camera_head = section("CAMERA");
    m_content.append(*m_camera_head);
    m_content.append(m_camera);
    m_content.append(m_revert);

    m_body.add_css_class("info-body");
    m_body.append(m_empty);
    m_body.append(m_content);
    m_scroll.set_child(m_body);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scroll.set_vexpand(true);
    append(m_scroll);

    m_content.set_visible(false);
}

void InfoPanel::build_fields() {
    using F = Field;
    m_rows.reserve(5);
    for (F f : {F::Title, F::Taken, F::Place, F::Author, F::Copyright}) {
        auto e = Gtk::make_managed<Gtk::Entry>();
        e->set_name(std::string("info.") + model::meta::field_name(f));
        e->set_placeholder_text(hint(f));
        e->add_css_class("info-entry");
        m_rows.push_back({f, e, false});
    }
    // The rows vector does not grow after this, so the pointers below hold.
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        TextRow* row = &m_rows[i];
        row->entry->signal_changed().connect([this, row] {
            if (m_painting) return;
            row->dirty = true;
            row->entry->remove_css_class("error");
        });
        row->entry->signal_activate().connect([this, row] { commit(*row); });
        auto focus = Gtk::EventControllerFocus::create();
        focus->signal_leave().connect([this, row] { commit(*row); });
        row->entry->add_controller(focus);
    }

    // Title first, then the description, then date / place / author.
    m_fields.append(*caption(caption_of(F::Title)));
    m_fields.append(*m_rows[0].entry);

    m_fields.append(*caption(caption_of(F::Description)));
    m_desc.set_wrap_mode(Gtk::WrapMode::WORD_CHAR);
    m_desc.set_accepts_tab(false);
    m_desc.set_top_margin(6);
    m_desc.set_bottom_margin(6);
    m_desc.set_left_margin(8);
    m_desc.set_right_margin(8);
    m_desc.add_css_class("info-desc");
    m_desc.set_size_request(-1, 72);
    m_desc.get_buffer()->signal_changed().connect([this] {
        if (!m_painting) m_desc_dirty = true;
    });
    {
        auto focus = Gtk::EventControllerFocus::create();
        focus->signal_leave().connect([this] { commit_description(); });
        m_desc.add_controller(focus);
    }
    auto frame = Gtk::make_managed<Gtk::Frame>();
    frame->set_child(m_desc);
    frame->add_css_class("info-desc-frame");
    m_fields.append(*frame);

    for (std::size_t i = 1; i < m_rows.size(); ++i) {
        m_fields.append(*caption(caption_of(m_rows[i].field)));
        m_fields.append(*m_rows[i].entry);
    }
}

// ── painting ────────────────────────────────────────────────────────────────

void InfoPanel::show(const model::Library& lib, const Ids& ids) {
    flush();   // an edit typed for the photos shown so far goes to THEM
    m_ids.clear();
    for (const auto& id : ids) if (lib.find(id)) m_ids.push_back(id);
    m_sum = model::meta::summarize(lib, m_ids);

    m_painting = true;
    const bool any = m_sum.count > 0;
    m_empty.set_visible(!any);
    m_content.set_visible(any);
    if (any) {
        paint_preview(lib);
        m_heading.set_text(m_sum.heading);
        m_sub.set_text(m_sum.subheading);
        paint_stars();

        const bool many = m_sum.count > 1;
        for (auto& row : m_rows) {
            const auto& sh = m_sum.field(row.field);
            row.dirty = false;
            row.entry->remove_css_class("error");
            row.entry->set_text(sh.value);
            row.entry->set_placeholder_text(sh.mixed ? "Multiple values" : hint(row.field));
            row.entry->set_tooltip_text(many ? "Typing here sets all " + std::to_string(m_sum.count) +
                                                   " photos"
                                             : std::string{});
        }
        m_desc.get_buffer()->set_text(m_sum.description.value);
        m_desc.set_tooltip_text(m_sum.description.mixed ? "Multiple values -- typing here sets them all"
                                                        : "");
        m_desc_dirty = false;
        paint_tags();
        paint_facts();
    }
    m_painting = false;
}

void InfoPanel::paint_preview(const model::Library& lib) {
    while (auto* c = m_preview.get_first_child()) m_preview.remove(*c);
    if (m_ids.size() == 1) {
        const auto* p = lib.find(m_ids.front());
        auto t = Gtk::make_managed<Thumbnail>(*p, kPreview);
        t->set_badges(false);   // s009: the preview is big enough to speak for itself
        // The photo's own shape, not the grid's square.
        const int h = p->width > 0 ? std::clamp(kPreview * p->height / p->width, 120, 360) : kPreview;
        t->set_frame(kPreview, h);
        m_preview.append(*t);
    } else {
        std::vector<model::Photo> four;
        for (const auto& id : m_ids) {
            if (four.size() == 4) break;
            four.push_back(*lib.find(id));
        }
        m_preview.append(*Gtk::make_managed<FolderCover>(std::move(four), kPreview));
    }
}

void InfoPanel::paint_stars() {
    for (int i = 0; i < 5; ++i) {
        auto* b = m_star[std::size_t(i)];
        const bool on = !m_sum.rating_mixed && i < m_sum.rating;
        b->set_label(on ? "★" : "☆");   // ★ / ☆
        if (on) b->add_css_class("on"); else b->remove_css_class("on");
    }
    const bool rejected = !m_sum.rating_mixed && m_sum.rating == model::meta::kRejected;
    if (m_reject) {
        if (rejected) m_reject->add_css_class("on"); else m_reject->remove_css_class("on");
    }
    m_stars_note.set_text(m_sum.rating_mixed ? "mixed" : rejected ? "rejected"
                          : m_sum.rating == 0 ? "not rated" : "");
}

void InfoPanel::paint_tags() {
    while (auto* c = m_tags.get_child_at_index(0)) m_tags.remove(*c);
    if (m_sum.tags.empty()) {
        auto none = Gtk::make_managed<Gtk::Label>("No tags yet");
        none->add_css_class("info-caption");
        m_tags.append(*none);
        return;
    }
    for (const auto& tc : m_sum.tags) {
        const bool all = tc.count == m_sum.count;
        auto chip = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 2);
        chip->add_css_class("tag-chip");
        if (!all) chip->add_css_class("partial");
        std::string text = tc.tag;
        if (!all) text += "  " + std::to_string(tc.count) + "/" + std::to_string(m_sum.count);
        auto l = Gtk::make_managed<Gtk::Label>(text);
        chip->append(*l);
        const std::string tag = tc.tag;
        if (!all) {
            auto plus = Gtk::make_managed<Gtk::Button>("+");
            plus->set_has_frame(false);
            plus->add_css_class("tag-btn");
            plus->set_tooltip_text("Tag all " + std::to_string(m_sum.count) + " photos");
            plus->signal_clicked().connect([this, tag] {
                if (on_add_tags) on_add_tags(m_ids, tag);
            });
            chip->append(*plus);
        }
        auto x = Gtk::make_managed<Gtk::Button>("×");   // ×
        x->set_has_frame(false);
        x->add_css_class("tag-btn");
        x->set_tooltip_text(m_sum.count == 1 ? "Remove this tag" : "Remove from every selected photo");
        x->signal_clicked().connect([this, tag] {
            if (on_remove_tag) on_remove_tag(m_ids, tag);
        });
        chip->append(*x);
        m_tags.append(*chip);
    }
}

void InfoPanel::paint_facts() {
    paint_grid(m_facts, m_sum.facts);
    paint_grid(m_camera, m_sum.camera);
    const bool cam = !m_sum.camera.empty();
    m_camera.set_visible(cam);
    if (m_camera_head) m_camera_head->set_visible(cam);
}

void InfoPanel::paint_grid(Gtk::Grid& g, const std::vector<std::pair<std::string, std::string>>& rows) {
    while (auto* c = g.get_first_child()) g.remove(*c);
    int r = 0;
    for (const auto& [k, v] : rows) {
        auto kl = Gtk::make_managed<Gtk::Label>(k);
        kl->set_xalign(0.0f);
        kl->set_yalign(0.0f);
        kl->add_css_class("info-key");
        auto vl = Gtk::make_managed<Gtk::Label>(v);
        vl->set_xalign(0.0f);
        vl->set_wrap(true);
        vl->set_wrap_mode(Pango::WrapMode::WORD_CHAR);
        vl->set_max_width_chars(1);
        vl->set_selectable(true);
        vl->set_hexpand(true);
        vl->add_css_class("info-value");
        g.attach(*kl, 0, r);
        g.attach(*vl, 1, r);
        ++r;
    }
}

// ── committing ──────────────────────────────────────────────────────────────

void InfoPanel::flush() {
    for (auto& row : m_rows) if (row.dirty) commit(row);
    if (m_desc_dirty) commit_description();
}

void InfoPanel::commit(TextRow& row) {
    if (m_painting || !row.dirty || m_ids.empty()) return;
    const std::string text = row.entry->get_text();
    const auto& sh = m_sum.field(row.field);
    if ((sh.mixed && text.empty()) || (!sh.mixed && text == sh.value)) { row.dirty = false; return; }
    if (row.field == Field::Taken && !model::meta::valid_taken(text)) {
        // Stay dirty and say why; the photos keep their date.
        row.entry->add_css_class("error");
        row.entry->set_tooltip_text("Use YYYY-MM-DD HH:MM, e.g. 2026-08-14 10:22");
        return;
    }
    row.dirty = false;
    const Ids ids = m_ids;   // the callback may repaint this panel
    if (on_field) on_field(ids, row.field, text);
}

void InfoPanel::commit_description() {
    if (m_painting || !m_desc_dirty || m_ids.empty()) return;
    m_desc_dirty = false;
    const std::string text = m_desc.get_buffer()->get_text();
    const auto& sh = m_sum.description;
    if ((sh.mixed && text.empty()) || (!sh.mixed && text == sh.value)) return;
    const Ids ids = m_ids;
    if (on_field) on_field(ids, Field::Description, text);
}

void InfoPanel::set_rating(int n) {
    if (m_ids.empty()) return;
    flush();
    const int to = (!m_sum.rating_mixed && m_sum.rating == n) ? 0 : n;   // click the current: clear
    if (on_rating) on_rating(m_ids, to);
}

}  // namespace photos
