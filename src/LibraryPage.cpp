#include "LibraryPage.hpp"
#include "Thumbnail.hpp"

#include <gtkmm/flowboxchild.h>
#include <gtkmm/image.h>

#include <algorithm>
#include <glibmm/markup.h>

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
    m_toolbar.append(*small);
    m_toolbar.append(m_zoom);
    m_toolbar.append(*big);
    m_toolbar.append(m_source);
    append(m_toolbar);

    m_grid.add_css_class("lib-grid");
    m_grid.set_selection_mode(Gtk::SelectionMode::SINGLE);
    m_grid.set_activate_on_single_click(false);
    m_grid.set_homogeneous(true);
    m_grid.set_max_children_per_line(40);
    m_grid.set_valign(Gtk::Align::START);
    m_grid.signal_selected_children_changed().connect([this] {
        const auto sel = m_grid.get_selected_children();
        std::string id;
        if (!sel.empty()) {
            const int i = sel.front()->get_index();
            if (i >= 0 && i < int(m_ids.size())) id = m_ids[i];
        }
        if (on_selected) on_selected(id);
    });
    m_scroll.set_child(m_grid);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scroll.set_vexpand(true);
    append(m_scroll);
}

void LibraryPage::show(const model::Library& lib, const std::string& folder) {
    clear_flowbox(m_grid);
    m_thumbs.clear();
    m_ids.clear();

    const auto shown = lib.in_folder(folder);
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

    if (const auto* f = folder.empty() ? nullptr : lib.folder(folder)) {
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
    m_sub.set_text(m_summary);
    m_source.set_text("Source: " + lib.source());
}

void LibraryPage::set_step(int step) {
    const int last = int(model::thumb_sizes().size()) - 1;
    step = std::clamp(step, 0, last);
    if (step == m_step) return;
    m_step = step;
    if (int(m_zoom.get_value() + 0.5) != step) m_zoom.set_value(step);
    for (auto* t : m_thumbs) t->set_size(model::thumb_sizes()[m_step]);
}

void LibraryPage::say_selected(const model::Photo* p) {
    if (!p) { m_sub.set_text(m_summary); return; }
    m_sub.set_text(p->name + "  ·  " + model::pretty_date(p->taken) + "  ·  " +
                   std::to_string(p->width) + " × " + std::to_string(p->height));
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
    append(m_header);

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
        auto sub = Gtk::make_managed<Gtk::Label>(
            std::to_string(f.count) + (f.count == 1 ? " photo" : " photos") + "  ·  " +
            model::pretty_date(f.newest));
        sub->add_css_class("card-sub");
        sub->set_xalign(0.0f);
        card->append(*pic);
        card->append(*title);
        card->append(*sub);
        m_grid.append(*card);
        m_paths.push_back(f.path);
    }
}

}  // namespace photos
