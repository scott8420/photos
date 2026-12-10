#include "LibraryPage.hpp"
#include "Thumbnail.hpp"

#include <gtkmm/flowboxchild.h>
#include <gtkmm/image.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturelongpress.h>
#include <gtkmm/dragsource.h>
#include <gtkmm/widgetpaintable.h>
#include <gdkmm/contentprovider.h>
#include <gtkmm/button.h>
#include <gtkmm/menubutton.h>
#include <gtkmm/popover.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturelongpress.h>
#include <gtkmm/scrolledwindow.h>

#include <algorithm>
#include <glibmm/markup.h>
#include "model/Search.hpp"

// LibraryPage.cpp -- the two library surfaces. They paint what the model
// says; the Shell decides what they show.

namespace photos {

namespace {

void clear_flowbox(Gtk::FlowBox& box) {
    while (auto* c = box.get_child_at_index(0)) box.remove(*c);
}

void header_labels(Gtk::Box& header, Gtk::Label& title, Gtk::Label& sub) {
    header.add_css_class("lib-header");
    title.set_xalign(0.0f);
    title.add_css_class("hero-title");
    sub.set_xalign(0.0f);
    sub.add_css_class("hero-sub");
    sub.set_ellipsize(Pango::EllipsizeMode::END);
}

}  // namespace

LibraryPage::LibraryPage(std::string_view name)
    : widgets::Box(name, Gtk::Orientation::VERTICAL, 0),
      m_header("library.header", Gtk::Orientation::VERTICAL, 4),
      m_title("library.title", "All photos"),
      m_sub("library.sub"),
      m_chip("library.chip", Gtk::Orientation::HORIZONTAL, 4),
      m_chip_label("library.chip.label"),
      m_chip_clear("library.chip.clear"),
      m_toolbar("library.toolbar", Gtk::Orientation::HORIZONTAL, 8),
      m_zoom(Gtk::Orientation::HORIZONTAL),
      m_source("library.source"),
      m_filter_clear("library.filter_clear"),
      m_view_button("library.view"),
      m_slides_button("library.slideshow"),
      m_main("library.main", Gtk::Orientation::HORIZONTAL, 0),
      m_scroll("library.scroll"),
      m_grid("library.grid") {
    header_labels(m_header, m_title, m_sub);
    auto title_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
    title_row->append(m_title);
    m_chip.add_css_class("chip");
    m_chip.set_valign(Gtk::Align::CENTER);
    m_chip_clear.set_icon_name("window-close-symbolic");
    m_chip_clear.set_has_frame(false);
    m_chip_clear.set_tooltip_text("Show every folder");
    m_chip_clear.signal_clicked().connect([this] { if (on_clear_folder) on_clear_folder(); });
    m_chip.append(m_chip_label);
    m_chip.append(m_chip_clear);
    m_chip.set_visible(false);
    title_row->append(m_chip);
    m_header.append(*title_row);
    m_header.append(m_sub);
    append(m_header);

    // The size of the thumbnails: the one control this page earns in s001.
    m_toolbar.add_css_class("lib-toolbar");
    auto small = Gtk::make_managed<Gtk::Image>();
    small->set_from_icon_name("zoom-out-symbolic");
    auto big = Gtk::make_managed<Gtk::Image>();
    big->set_from_icon_name("zoom-in-symbolic");
    m_zoom.set_name("library.zoom");
    m_zoom.add_css_class("zoom");
    m_zoom.set_range(0, double(model::thumb_sizes().size() - 1));
    m_zoom.set_increments(1, 1);
    m_zoom.set_round_digits(0);
    m_zoom.set_draw_value(false);
    m_zoom.set_value(m_step);
    m_zoom.set_tooltip_text("Thumbnail size");
    m_zoom.signal_value_changed().connect([this] { set_step(int(m_zoom.get_value() + 0.5)); });
    m_source.add_css_class("source-note");
    m_source.set_hexpand(true);
    m_source.set_xalign(1.0f);
    m_source.set_ellipsize(Pango::EllipsizeMode::START);   // s014: never widen the window
    m_toolbar.append(*small);
    m_toolbar.append(m_zoom);
    m_toolbar.append(*big);
    // s014: the search box -- what it holds is the filter's query, searched
    // as you type (SearchEntry waits a beat). Esc in it clears it.
    m_search.set_name("library.search");
    m_search.set_placeholder_text("Search  (Ctrl+F)");
    m_search.set_tooltip_text(
        "Words look everywhere: name, title, place, tags, camera, folder, month.\n"
        "\"red door\"  a phrase      -blurry  leave out\n"
        "camera:fuji   lens:35   place:lisbon   tag:beach  (or #beach)\n"
        "in:garden  (folder)   name:IMG_20   stars:3\n"
        "year:2024   month:june   month:2024-06   after:2024-05   before:2024-07");
    m_search.set_size_request(190, -1);
    m_search.add_css_class("search");
    m_search.signal_search_changed().connect([this] {
        if (m_filling) return;
        auto f = m_filter;
        f.query = m_search.get_text();
        set_filter(f);
    });
    m_search.signal_stop_search().connect([this] {
        if (m_search.get_text().empty()) { m_grid.grab_focus(); return; }
        m_search.set_text("");
    });
    m_toolbar.append(m_search);
    // s009: the filter bar -- rating and tag, and an x that clears both.
    {
        auto ratings = Gtk::StringList::create({});
        for (const auto& c : model::rating_choices()) ratings->append(c.label);
        m_rating_dd.set_model(ratings);
        m_rating_dd.set_name("library.filter_rating");
        m_rating_dd.set_tooltip_text("Show photos by rating  (keys 1-5 rate, 0 clears, X rejects)");
        m_rating_dd.add_css_class("filter");
        m_rating_dd.property_selected().signal_changed().connect([this] {
            if (m_filling) return;
            const auto i = m_rating_dd.get_selected();
            const auto& c = model::rating_choices();
            if (i >= c.size()) return;
            auto f = m_filter;
            f.rating = c[i].rating;
            f.min_stars = c[i].min_stars;
            set_filter(f);
        });
        m_tag_list = Gtk::StringList::create({"Any tag"});
        m_tag_values = {""};
        m_tag_dd.set_model(m_tag_list);
        m_tag_dd.set_name("library.filter_tag");
        m_tag_dd.set_tooltip_text("Show photos with this tag");
        m_tag_dd.add_css_class("filter");
        m_tag_dd.property_selected().signal_changed().connect([this] {
            if (m_filling) return;
            const auto i = m_tag_dd.get_selected();
            if (i >= m_tag_values.size()) return;
            auto f = m_filter;
            f.tag = m_tag_values[i];
            set_filter(f);
        });
        m_filter_clear.set_icon_name("edit-clear-symbolic");
        m_filter_clear.set_tooltip_text("Show every photo again");
        m_filter_clear.add_css_class("ghost");
        m_filter_clear.add_css_class("small");
        m_filter_clear.set_visible(false);
        m_filter_clear.signal_clicked().connect([this] { set_filter({}); });
        m_toolbar.append(m_rating_dd);
        m_toolbar.append(m_tag_dd);
        m_toolbar.append(m_filter_clear);
    }
    m_toolbar.append(m_source);
    // s006: the viewer -- one photo big, or all of them in turn.
    auto view_from_selection = [this](bool play) {
        if (m_ids.empty() || !on_view) return;
        const auto sel = selected();
        on_view(sel.empty() ? m_ids.front() : sel.front(), play);
    };
    m_view_button.set_icon_name("view-fullscreen-symbolic");
    m_view_button.set_tooltip_text("View the selected photo  (Enter / double-click)");
    m_slides_button.set_icon_name("media-playback-start-symbolic");
    m_slides_button.set_tooltip_text("Slideshow from the selected photo");
    for (auto* b : {&m_view_button, &m_slides_button}) {
        b->add_css_class("ghost");
        b->add_css_class("small");
    }
    m_view_button.signal_clicked().connect([view_from_selection] { view_from_selection(false); });
    m_slides_button.signal_clicked().connect([view_from_selection] { view_from_selection(true); });
    m_toolbar.append(m_view_button);
    m_toolbar.append(m_slides_button);
    append(m_toolbar);

    m_grid.add_css_class("lib-grid");
    // s002: MULTIPLE -- click selects one, Ctrl+click adds, Shift+click a
    // range, Ctrl+A all (FlowBox's own keys), drag on the background a band.
    m_grid.set_selection_mode(Gtk::SelectionMode::MULTIPLE);
    m_grid.set_activate_on_single_click(false);
    m_grid.set_homogeneous(true);
    m_grid.set_max_children_per_line(40);
    m_grid.set_valign(Gtk::Align::START);
    m_grid.signal_selected_children_changed().connect([this] {
        if (m_quiet) return;
        if (on_selected) on_selected(selected());
    });
    // s011: right-click / long-press a tile -> the photo menu, at the pointer.
    m_photo_menu.set_parent(*this);
    m_photo_menu.set_has_arrow(false);
    m_photo_menu.set_halign(Gtk::Align::START);
    auto pop_at = [this](double gx, double gy) {
        auto* c = m_grid.get_child_at_pos(int(gx), int(gy));
        const int i = c ? c->get_index() : -1;
        if (i < 0 || i >= int(m_ids.size()) || !m_photo_menu.get_menu_model()) return;
        if (!c->is_selected()) select({m_ids[std::size_t(i)]});
        double px = 0, py = 0;
        m_grid.translate_coordinates(*this, gx, gy, px, py);
        m_photo_menu.set_pointing_to(Gdk::Rectangle(int(px), int(py), 1, 1));
        m_photo_menu.popup();
    };
    auto right = Gtk::GestureClick::create();
    right->set_button(GDK_BUTTON_SECONDARY);
    right->signal_pressed().connect([pop_at](int, double x, double y) { pop_at(x, y); });
    m_grid.add_controller(right);
    auto hold = Gtk::GestureLongPress::create();
    hold->set_touch_only(true);
    hold->signal_pressed().connect([pop_at](double x, double y) { pop_at(x, y); });
    m_grid.add_controller(hold);

    // s012: drag tiles (onto an album in the sidebar). The selection goes;
    // a tile outside it is selected first. Capture phase, so a drag that
    // starts on a tile is a drag, not the grid's rubber band.
    auto drag = Gtk::DragSource::create();
    drag->set_actions(Gdk::DragAction::COPY);
    drag->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    drag->signal_prepare().connect([this, d = drag.get()](double x, double y) -> Glib::RefPtr<Gdk::ContentProvider> {
        auto* c = m_grid.get_child_at_pos(int(x), int(y));
        const int i = c ? c->get_index() : -1;
        if (i < 0 || i >= int(m_ids.size())) return {};
        if (!c->is_selected()) select({m_ids[std::size_t(i)]});
        std::string text = kDragPrefix;
        for (const auto& id : selected()) text += "\n" + id;
        if (i < int(m_thumbs.size()))
            d->set_icon(Gtk::WidgetPaintable::create(*m_thumbs[std::size_t(i)]), 24, 24);
        Glib::Value<Glib::ustring> v;
        v.init(Glib::Value<Glib::ustring>::value_type());
        v.set(text);
        return Gdk::ContentProvider::create(v);
    }, false);
    m_grid.add_controller(drag);

    // s006: double-click or Enter on a tile opens the viewer on it.
    m_grid.signal_child_activated().connect([this](Gtk::FlowBoxChild* c) {
        const int i = c ? c->get_index() : -1;
        if (i >= 0 && i < int(m_ids.size()) && on_view) on_view(m_ids[std::size_t(i)], false);
    });
    m_scroll.set_child(m_grid);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scroll.set_vexpand(true);
    m_scroll.set_hexpand(true);

    // The info drawer: docked right of the grid, sliding in.
    m_main.append(m_scroll);
    m_main.set_vexpand(true);
    append(m_main);
}

LibraryPage::~LibraryPage() { m_photo_menu.unparent(); }

void LibraryPage::set_photo_menu(const Glib::RefPtr<Gio::MenuModel>& menu) {
    m_photo_menu.set_menu_model(menu);
}

std::vector<std::string> LibraryPage::selected() const {
    std::vector<int> at;
    for (const auto* c : const_cast<widgets::FlowBox&>(m_grid).get_selected_children())
        at.push_back(c->get_index());
    std::sort(at.begin(), at.end());
    std::vector<std::string> ids;
    for (int i : at) if (i >= 0 && i < int(m_ids.size())) ids.push_back(m_ids[std::size_t(i)]);
    return ids;
}

void LibraryPage::select(const std::vector<std::string>& ids) {
    m_quiet = true;
    m_grid.unselect_all();
    Gtk::FlowBoxChild* first = nullptr;
    for (std::size_t i = 0; i < m_ids.size(); ++i) {
        if (std::find(ids.begin(), ids.end(), m_ids[i]) == ids.end()) continue;
        if (auto* c = m_grid.get_child_at_index(int(i))) {
            m_grid.select_child(*c);
            if (!first) first = c;
        }
    }
    m_quiet = false;
    if (on_selected) on_selected(selected());
}

void LibraryPage::show(const model::Library& lib, const std::string& folder) {
    clear_flowbox(m_grid);
    m_thumbs.clear();
    m_ids.clear();
    m_lib = &lib;
    m_folder = folder;

    // s009: the tags this folder has, for the tag drop-down. A tag chosen
    // that is no longer here drops out of the filter.
    {
        const auto tags = model::tags_in(lib, folder);
        m_filling = true;
        std::vector<Glib::ustring> labels = {"Any tag"};
        m_tag_values = {""};
        guint at = 0;
        for (const auto& t : tags) {
            if (t.tag == m_filter.tag) at = guint(m_tag_values.size());
            labels.push_back("#" + t.tag + "  (" + std::to_string(t.count) + ")");
            m_tag_values.push_back(t.tag);
        }
        if (at == 0) m_filter.tag.clear();
        m_tag_list->splice(0, m_tag_list->get_n_items(), labels);
        m_tag_dd.set_selected(at);
        m_tag_dd.set_sensitive(m_tag_values.size() > 1);
        const auto& c = model::rating_choices();
        for (guint i = 0; i < c.size(); ++i)
            if (c[i].rating == m_filter.rating &&
                (m_filter.rating != model::Filter::Rating::AtLeast || c[i].min_stars == m_filter.min_stars))
                m_rating_dd.set_selected(i);
        if (std::string(m_search.get_text()) != m_filter.query) m_search.set_text(m_filter.query);   // s014
        m_filling = false;
        m_filter_clear.set_visible(m_filter.active());
    }

    auto all = lib.in_folder(folder);
    auto shown = m_filter.apply(lib, folder);
    // s012: an album narrows to its photos (by path).
    if (!m_album_name.empty()) {
        auto in_album = [this](const model::Photo* p) {
            return std::binary_search(m_album_paths.begin(), m_album_paths.end(), p->path);
        };
        std::erase_if(all, [&](const model::Photo* p) { return !in_album(p); });
        std::erase_if(shown, [&](const model::Photo* p) { return !in_album(p); });
    }
    const int size = model::thumb_sizes()[m_step];
    for (const auto* p : shown) {
        auto card = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
        card->add_css_class("thumb-card");
        auto t = Gtk::make_managed<Thumbnail>(*p, size);
        auto cap = Gtk::make_managed<Gtk::Label>(model::pretty_date(p->taken));
        cap->add_css_class("thumb-caption");
        cap->set_ellipsize(Pango::EllipsizeMode::END);
        cap->set_max_width_chars(1);   // never widen the tile
        card->append(*t);
        card->append(*cap);
        m_grid.append(*card);
        m_thumbs.push_back(t);
        m_ids.push_back(p->id);
    }

    if (!m_album_name.empty()) {   // s012
        m_title.set_text(m_album_name);
        m_chip_label.set_text("Album");
        m_chip.set_visible(true);
        m_summary = all.empty()
            ? std::string("Empty album \u2014 drag photos onto it in the sidebar, or right-click a photo \u2192 Add to album")
            : std::to_string(all.size()) + (all.size() == 1 ? " photo" : " photos");
    } else if (const auto* f = folder.empty() ? nullptr : lib.folder(folder)) {
        m_title.set_text(f->name);
        m_chip_label.set_text("Folder");
        m_chip.set_visible(true);
        m_summary = std::to_string(shown.size()) + (shown.size() == 1 ? " photo" : " photos") +
                    " · newest " + model::pretty_date(f->newest);
    } else {
        m_title.set_text("All photos");
        m_chip.set_visible(false);
        m_summary = lib.summary();
    }
    // s009: say what the filter left.
    if (m_filter.active()) {
        m_summary = std::to_string(shown.size()) + " of " + std::to_string(all.size()) + " shown  \u00b7  " +
                    m_filter.describe();
        if (shown.empty()) m_summary += "  \u2014  nothing matches; the x by the filters shows all";
    }
    m_sub.set_text(m_summary);
    m_source.set_text("Source: " + lib.source());
}

void LibraryPage::set_album(const std::string& name, const std::vector<std::string>& paths) {
    auto sorted = paths;
    std::sort(sorted.begin(), sorted.end());
    if (name == m_album_name && sorted == m_album_paths) return;
    m_album_name = name;
    m_album_paths = std::move(sorted);
    const auto keep = selected();
    if (m_lib) show(*m_lib, m_folder);
    select(keep);
}

void LibraryPage::set_filter(const model::Filter& f) {
    if (f == m_filter) return;
    m_filter = f;
    const auto keep = selected();
    if (m_lib) show(*m_lib, m_folder);
    select(keep);   // those still shown stay selected (fires on_selected)
    if (on_filter_changed) on_filter_changed();
}

void LibraryPage::focus_search() {
    m_search.grab_focus();
    m_search.select_region(0, -1);
}

void LibraryPage::update_ratings(const model::Library& lib) {
    for (auto* t : m_thumbs)
        if (const auto* p = lib.find(t->id())) {
            t->set_rating(p->rating);
            t->set_develop(p->develop);   // s016
        }
}

void LibraryPage::set_step(int step) {
    const int last = int(model::thumb_sizes().size()) - 1;
    step = std::clamp(step, 0, last);
    if (step == m_step) return;
    m_step = step;
    if (int(m_zoom.get_value() + 0.5) != step) m_zoom.set_value(step);
    for (auto* t : m_thumbs) t->set_size(model::thumb_sizes()[m_step]);
}

void LibraryPage::say(const std::string& text) { m_sub.set_text(text); }

void LibraryPage::say_selected(const model::Library& lib, const std::vector<std::string>& ids) {
    if (ids.empty()) { m_sub.set_text(m_summary); return; }
    if (ids.size() > 1) { m_sub.set_text(std::to_string(ids.size()) + " photos selected"); return; }
    const auto* p = lib.find(ids.front());
    if (!p) { m_sub.set_text(m_summary); return; }
    m_sub.set_text((p->title.empty() ? p->name : p->title) + "  ·  " + model::pretty_date(p->taken) +
                   "  ·  " + std::to_string(p->width) + " × " + std::to_string(p->height));
}

FoldersPage::FoldersPage(std::string_view name)
    : widgets::Box(name, Gtk::Orientation::VERTICAL, 0),
      m_header("folders.header", Gtk::Orientation::VERTICAL, 4),
      m_title("folders.title", "Folders"),
      m_sub("folders.sub"),
      m_scroll("folders.scroll"),
      m_grid("folders.grid") {
    header_labels(m_header, m_title, m_sub);
    m_header.append(m_title);
    m_header.append(m_sub);
    // s007: the library folders, under the title.
    m_roots.set_name("folders.roots");
    m_roots.add_css_class("root-chips");
    m_roots.set_halign(Gtk::Align::START);
    m_roots_scroll.add_css_class("root-chips-row");
    m_roots_scroll.set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::NEVER);
    m_roots_scroll.set_propagate_natural_height(true);
    m_roots_scroll.set_child(m_roots);
    append(m_header);
    append(m_roots_scroll);

    m_grid.add_css_class("lib-grid");
    m_grid.set_selection_mode(Gtk::SelectionMode::NONE);
    m_grid.set_activate_on_single_click(true);
    m_grid.set_homogeneous(true);
    m_grid.set_max_children_per_line(12);
    m_grid.set_valign(Gtk::Align::START);
    m_grid.signal_child_activated().connect([this](Gtk::FlowBoxChild* c) {
        const int i = c ? c->get_index() : -1;
        if (i >= 0 && i < int(m_paths.size()) && on_open) on_open(m_paths[i]);
    });
    m_scroll.set_child(m_grid);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scroll.set_vexpand(true);
    append(m_scroll);

    m_menu.set_has_arrow(false);
    m_menu.add_css_class("menu");
    m_menu.set_child(m_menu_box);
    m_menu.set_parent(*this);   // s008: the folders' right-click menu
}

// s008: a right-click (or a long press) opens a small menu of what can be
// done to this folder. "Remove from library" shows only on a library folder
// (a chip, or the card of a folder that is one).
void FoldersPage::open_menu(Gtk::Widget& on, double x, double y, const std::string& path,
                            bool can_open, bool can_hide) {
    while (auto* c = m_menu_box.get_first_child()) m_menu_box.remove(*c);
    const bool is_root = std::find(m_root_paths.begin(), m_root_paths.end(), path) != m_root_paths.end();
    auto item = [&](const char* label, std::function<void()> act) {
        auto b = Gtk::make_managed<Gtk::Button>(label);
        b->set_has_frame(false);
        if (auto* l = dynamic_cast<Gtk::Label*>(b->get_child())) l->set_xalign(0.0f);
        b->signal_clicked().connect([this, act] { m_menu.popdown(); act(); });
        m_menu_box.append(*b);
    };
    if (can_open) item("Open", [this, path] { if (on_open) on_open(path); });
    if (can_hide) item("Hide from Photos", [this, path] { if (on_hide) on_hide(path); });
    if (is_root) item("Remove from library", [this, path] { if (on_remove_root) on_remove_root(path); });
    double px = x, py = y;
    on.translate_coordinates(*this, x, y, px, py);
    m_menu.set_pointing_to(Gdk::Rectangle(int(px), int(py), 1, 1));
    m_menu.popup();
}

// s008: a right-click (or a long press) opens a small menu of what can be
// done to this folder. "Remove from library" shows only on a library folder
// (a chip, or the card of a folder that is one).
void FoldersPage::attach_menu(Gtk::Widget& on, const std::string& path, bool can_open, bool can_hide) {
    auto click = Gtk::GestureClick::create();
    click->set_button(GDK_BUTTON_SECONDARY);
    click->signal_pressed().connect([this, &on, path, can_open, can_hide, c = click.get()](int, double x, double y) {
        c->set_state(Gtk::EventSequenceState::CLAIMED);
        open_menu(on, x, y, path, can_open, can_hide);
    });
    on.add_controller(click);
    auto press = Gtk::GestureLongPress::create();
    press->signal_pressed().connect([this, &on, path, can_open, can_hide](double x, double y) {
        open_menu(on, x, y, path, can_open, can_hide);
    });
    on.add_controller(press);
}

FoldersPage::~FoldersPage() { m_menu.unparent(); }

void FoldersPage::show_roots(const std::vector<RootChip>& roots, const std::vector<RootChip>& hidden) {
    while (auto* c = m_roots.get_first_child()) m_roots.remove(*c);
    m_root_paths.clear();
    for (const auto& r : roots) m_root_paths.push_back(r.path);
    for (const auto& r : roots) {
        auto chip = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
        chip->add_css_class("root-chip");
        if (r.missing) chip->add_css_class("missing");
        chip->set_tooltip_text(r.path);
        auto icon = Gtk::make_managed<Gtk::Image>();
        icon->set_from_icon_name(r.missing ? "dialog-warning-symbolic" : "folder-symbolic");
        auto name = Gtk::make_managed<Gtk::Label>(r.label);
        name->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
        name->set_max_width_chars(36);
        auto count = Gtk::make_managed<Gtk::Label>(r.missing ? std::string("not found") : std::to_string(r.count));
        count->add_css_class("root-count");
        auto x = Gtk::make_managed<Gtk::Button>();
        x->set_name("folders.roots.remove");
        x->set_icon_name("window-close-symbolic");
        x->set_has_frame(false);
        x->add_css_class("root-btn");
        x->set_tooltip_text("Stop showing photos from " + r.label + " (the files stay where they are)");
        const std::string path = r.path;
        x->signal_clicked().connect([this, path] { if (on_remove_root) on_remove_root(path); });
        chip->append(*icon);
        chip->append(*name);
        chip->append(*count);
        chip->append(*x);
        m_roots.append(*chip);
        attach_menu(*chip, r.path, !r.missing, false);
    }
    auto add = Gtk::make_managed<Gtk::Button>();
    add->set_name("folders.roots.add");
    add->add_css_class("root-add");
    auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    auto plus = Gtk::make_managed<Gtk::Image>();
    plus->set_from_icon_name("list-add-symbolic");
    box->append(*plus);
    box->append(*Gtk::make_managed<Gtk::Label>("Add folder"));
    add->set_child(*box);
    add->set_tooltip_text("Add a folder to scan (Ctrl+Shift+O)");
    add->signal_clicked().connect([this] { if (on_add_root) on_add_root(); });
    m_roots.append(*add);

    // s008: the hidden folders, one click from coming back.
    if (!hidden.empty()) {
        auto mb = Gtk::make_managed<Gtk::MenuButton>();
        mb->set_name("folders.roots.hidden");
        mb->add_css_class("root-hidden");
        mb->set_label(std::to_string(hidden.size()) + (hidden.size() == 1 ? " hidden folder" : " hidden folders"));
        mb->set_tooltip_text("Folders you hid -- show them again");
        auto pop = Gtk::make_managed<Gtk::Popover>();
        auto list = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
        list->set_margin(8);
        for (const auto& h : hidden) {
            auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
            auto name = Gtk::make_managed<Gtk::Label>(h.label);
            name->set_xalign(0.0f);
            name->set_hexpand(true);
            name->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
            name->set_max_width_chars(40);
            auto show = Gtk::make_managed<Gtk::Button>("Show");
            const std::string path = h.path;
            show->signal_clicked().connect([this, pop, path] { pop->popdown(); if (on_unhide) on_unhide(path); });
            row->append(*name);
            row->append(*show);
            list->append(*row);
        }
        if (hidden.size() > 1) {
            auto all = Gtk::make_managed<Gtk::Button>("Show all");
            all->set_halign(Gtk::Align::END);
            all->signal_clicked().connect([this, pop] { pop->popdown(); if (on_unhide) on_unhide(""); });
            list->append(*all);
        }
        pop->set_child(*list);
        mb->set_popover(*pop);
        m_roots.append(*mb);
    }
}

void FoldersPage::show(const model::Library& lib) {
    clear_flowbox(m_grid);
    m_paths.clear();
    const auto n = lib.folders().size();
    m_sub.set_text(n == 0 ? "No folders yet"
                          : std::to_string(n) + (n == 1 ? " folder" : " folders") + "  ·  " +
                                lib.summary().substr(0, lib.summary().find(" in ")));
    for (const auto& f : lib.folders()) {
        std::vector<model::Photo> cover;
        for (const auto& id : f.cover_ids)
            if (const auto* p = lib.find(id)) cover.push_back(*p);
        auto card = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 8);
        card->add_css_class("card");
        card->add_css_class("folder-card");
        card->set_name("folder." + f.name);
        card->set_tooltip_text(f.path);
        auto pic = Gtk::make_managed<FolderCover>(std::move(cover), 240);
        auto title = Gtk::make_managed<Gtk::Label>(f.name);
        title->add_css_class("card-title");
        title->set_xalign(0.0f);
        title->set_ellipsize(Pango::EllipsizeMode::END);
        title->set_hexpand(true);
        // s008: the card's x hides exactly this folder (its subfolders have
        // their own cards). The files stay; the Folders line brings it back.
        auto title_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 4);
        auto hide = Gtk::make_managed<Gtk::Button>();
        hide->set_name("folder.hide");
        hide->set_icon_name("window-close-symbolic");
        hide->set_has_frame(false);
        hide->add_css_class("card-hide");
        hide->set_valign(Gtk::Align::CENTER);
        hide->set_tooltip_text("Hide " + f.name + " from Photos (the files stay where they are)");
        const std::string fpath = f.path;
        hide->signal_clicked().connect([this, fpath] { if (on_hide) on_hide(fpath); });
        title_row->append(*title);
        title_row->append(*hide);
        auto sub = Gtk::make_managed<Gtk::Label>(
            std::to_string(f.count) + (f.count == 1 ? " photo" : " photos") + "  ·  " +
            model::pretty_date(f.newest));
        sub->add_css_class("card-sub");
        sub->set_xalign(0.0f);
        card->append(*pic);
        card->append(*title_row);
        card->append(*sub);
        attach_menu(*card, f.path, true, true);
        m_grid.append(*card);
        m_paths.push_back(f.path);
    }
}

// ── s014: the timeline ──────────────────────────────────────────────────────

TimelinePage::TimelinePage(std::string_view name)
    : widgets::Box(name, Gtk::Orientation::VERTICAL, 0),
      m_header("timeline.header", Gtk::Orientation::VERTICAL, 4),
      m_title("timeline.title", "Timeline"),
      m_sub("timeline.sub"),
      m_scroll("timeline.scroll") {
    header_labels(m_header, m_title, m_sub);
    m_header.append(m_title);
    m_header.append(m_sub);
    append(m_header);
    m_years.add_css_class("timeline");
    m_years.set_valign(Gtk::Align::START);
    m_scroll.set_child(m_years);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scroll.set_vexpand(true);
    append(m_scroll);
}

void TimelinePage::show(const model::Library& lib) {
    while (auto* c = m_years.get_first_child()) m_years.remove(*c);
    std::vector<const model::Photo*> all;
    for (const auto& p : lib.photos()) all.push_back(&p);
    const auto years = model::timeline::group(all);
    int months = 0;
    for (const auto& y : years) months += int(y.months.size());
    m_sub.set_text(all.empty() ? std::string("No photos yet")
                               : std::to_string(all.size()) + (all.size() == 1 ? " photo" : " photos") + " over " +
                                     std::to_string(months) + (months == 1 ? " month" : " months") +
                                     "  ·  click a month to see it");
    for (const auto& y : years) {
        auto section = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 8);
        section->add_css_class("timeline-year");
        // The year: a flat button, so the whole year is one click too.
        auto head = Gtk::make_managed<Gtk::Button>();
        head->set_has_frame(false);
        head->set_halign(Gtk::Align::START);
        head->add_css_class("year-head");
        const std::string ykey = y.year.empty() ? std::string(model::timeline::kUndated) : y.year;
        head->set_name("timeline.year." + ykey);
        auto hbox = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        auto big = Gtk::make_managed<Gtk::Label>(y.year.empty() ? std::string("Undated") : y.year);
        big->add_css_class("year-title");
        auto n = Gtk::make_managed<Gtk::Label>(std::to_string(y.count) + (y.count == 1 ? " photo" : " photos"));
        n->add_css_class("year-count");
        n->set_valign(Gtk::Align::BASELINE);
        hbox->append(*big);
        hbox->append(*n);
        head->set_child(*hbox);
        head->set_tooltip_text("Show every photo from " + model::timeline::label(ykey));
        head->signal_clicked().connect([this, ykey] { if (on_open) on_open(ykey); });
        section->append(*head);

        auto grid = Gtk::make_managed<Gtk::FlowBox>();
        grid->add_css_class("lib-grid");
        grid->set_selection_mode(Gtk::SelectionMode::NONE);
        grid->set_activate_on_single_click(true);
        grid->set_homogeneous(true);
        grid->set_max_children_per_line(12);
        grid->set_valign(Gtk::Align::START);
        auto keys = std::make_shared<std::vector<std::string>>();
        for (const auto& m : y.months) {
            std::vector<model::Photo> cover;
            for (const auto& id : m.cover_ids)
                if (const auto* p = lib.find(id)) cover.push_back(*p);
            auto card = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 8);
            card->add_css_class("card");
            card->add_css_class("folder-card");
            card->add_css_class("month-card");
            card->set_name("timeline.month." + m.key);
            auto pic = Gtk::make_managed<FolderCover>(std::move(cover), 200);
            const auto space = m.label.find(' ');
            auto title = Gtk::make_managed<Gtk::Label>(y.year.empty() || space == std::string::npos
                                                           ? m.label : m.label.substr(0, space));
            title->add_css_class("card-title");
            title->set_xalign(0.0f);
            auto sub = Gtk::make_managed<Gtk::Label>(std::to_string(m.count) + (m.count == 1 ? " photo" : " photos"));
            sub->add_css_class("card-sub");
            sub->set_xalign(0.0f);
            card->append(*pic);
            card->append(*title);
            card->append(*sub);
            card->set_tooltip_text(m.label);
            grid->append(*card);
            keys->push_back(m.key);
        }
        grid->signal_child_activated().connect([this, keys](Gtk::FlowBoxChild* c) {
            const int i = c ? c->get_index() : -1;
            if (i >= 0 && i < int(keys->size()) && on_open) on_open((*keys)[std::size_t(i)]);
        });
        section->append(*grid);
        m_years.append(*section);
    }
}

}  // namespace photos
