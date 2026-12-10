#include "ColourWindow.hpp"
#include "Registry.hpp"

#include <gdkmm/rgba.h>
#include <gtkmm/box.h>
#include <gtkmm/colordialog.h>
#include <gtkmm/flowbox.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/label.h>

#include <cairomm/context.h>

#include <cmath>

// ColourWindow.cpp -- see the header. The swatch painting is pmgr's.

namespace photos {

namespace col = model::colour;

namespace {

void rounded(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    const double r = 8;
    cr->begin_new_sub_path();
    cr->arc(w - r, r, r, -M_PI / 2, 0);
    cr->arc(w - r, h - r, r, 0, M_PI / 2);
    cr->arc(r, h - r, r, M_PI / 2, M_PI);
    cr->arc(r, r, r, M_PI, 3 * M_PI / 2);
    cr->close_path();
}

// A small picture of a tint: the three-stop gradient with the accent glow,
// inside x0 .. x0 + w.
void paint_tint(const Cairo::RefPtr<Cairo::Context>& cr, double x0, double w, int h, const col::Tint& t) {
    auto stop = [](const Cairo::RefPtr<Cairo::LinearGradient>& g, double at, col::Rgb c) {
        g->add_color_stop_rgb(at, c.r / 255.0, c.g / 255.0, c.b / 255.0);
    };
    auto lin = Cairo::LinearGradient::create(x0, 0, x0 + w * 0.35, h);
    stop(lin, 0, t.a);
    stop(lin, 0.55, t.b);
    stop(lin, 1, t.c);
    cr->rectangle(x0, 0, w, h);
    cr->set_source(lin);
    cr->fill();
    auto glow = Cairo::RadialGradient::create(x0 + w * 0.75, h * 0.15, 0, x0 + w * 0.75, h * 0.15, std::max(w, 30.0) * 0.6);
    glow->add_color_stop_rgba(0, t.accent.r / 255.0, t.accent.g / 255.0, t.accent.b / 255.0, 0.55);
    glow->add_color_stop_rgba(1, t.accent.r / 255.0, t.accent.g / 255.0, t.accent.b / 255.0, 0);
    cr->rectangle(x0, 0, w, h);
    cr->set_source(glow);
    cr->fill();
}

Gdk::RGBA to_rgba(col::Rgb c) {
    Gdk::RGBA x;
    x.set_rgba(c.r / 255.0, c.g / 255.0, c.b / 255.0, 1.0);
    return x;
}

col::Rgb from_rgba(const Gdk::RGBA& x) {
    auto ch = [](double v) { return static_cast<int>(std::lround(v * 255)); };
    return {ch(x.get_red()), ch(x.get_green()), ch(x.get_blue())};
}

std::string title_case(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

// The page tints the sidebar uses, for the "Each page its own" swatch.
const char* kPageStripes[] = {"magenta", "sky", "green", "rose"};

}  // namespace

ColourWindow::ColourWindow(Gtk::Window& parent, const col::Settings& now) : m_now(now) {
    set_name("shell.colour");
    registry::add("shell.colour", this);
    set_title("Colours");
    set_modal(true);
    set_resizable(false);
    set_transient_for(parent);
    set_hide_on_close(true);
    add_css_class("look");   // it wears the colour it is choosing
    add_css_class("colour-window");
    auto* hb = Gtk::make_managed<Gtk::HeaderBar>();
    hb->set_show_title_buttons(true);
    set_titlebar(*hb);

    auto* page = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 12);
    page->set_margin(20);

    auto* intro = Gtk::make_managed<Gtk::Label>(
        "Each page in its own colour, one colour for every page, or any colour of your own.");
    intro->set_xalign(0);
    intro->set_wrap(true);
    intro->add_css_class("dim-label");
    page->append(*intro);

    auto swatch = [&](Gtk::FlowBox* into, const std::string& name, const std::string& label,
                      std::function<void(const Cairo::RefPtr<Cairo::Context>&, int, int)> paint) {
        auto* b = Gtk::make_managed<Gtk::Button>();
        b->set_has_frame(false);
        b->add_css_class("swatch");
        b->set_tooltip_text(label);
        auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
        auto* da = Gtk::make_managed<Gtk::DrawingArea>();
        da->set_content_width(72);
        da->set_content_height(48);
        da->set_draw_func([paint](const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
            rounded(cr, w, h);
            cr->clip();
            paint(cr, w, h);
        });
        box->append(*da);
        auto* l = Gtk::make_managed<Gtk::Label>(label);
        l->add_css_class("caption");
        box->append(*l);
        b->set_child(*box);
        m_swatches.emplace_back(name, b);
        into->append(*b);
        return std::make_pair(b, da);
    };
    auto pick = [this](std::string name) {
        return [this, name] {
            auto s = m_now;
            s.tint = name;
            choose(s);
        };
    };

    // Each page its own: the Rouster look, a stripe of each page's colour.
    auto* first = Gtk::make_managed<Gtk::FlowBox>();
    first->set_selection_mode(Gtk::SelectionMode::NONE);
    first->set_max_children_per_line(2);
    first->set_min_children_per_line(2);
    first->set_column_spacing(6);
    {
        auto [b, da] = swatch(first, col::kPages, "Each page its own", [](const auto& cr, int w, int h) {
            const double sw = double(w) / std::size(kPageStripes);
            for (std::size_t i = 0; i < std::size(kPageStripes); ++i)
                paint_tint(cr, i * sw, sw, h, *col::find(kPageStripes[i]));
        });
        da->set_content_width(150);
        b->signal_clicked().connect(pick(col::kPages));
    }
    // Custom: its swatch re-applies the saved custom colour; the colour
    // button beside it picks a new one.
    {
        auto [b, da] = swatch(first, "custom", "Custom", [this](const auto& cr, int w, int h) {
            paint_tint(cr, 0, w, h, col::derive(col::parse_hex(m_now.custom).value_or(col::Rgb{232, 76, 166})));
        });
        m_custom_paint = da;
        b->signal_clicked().connect(pick("custom"));
    }
    auto* top = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
    top->append(*first);
    auto* mine = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 6);
    mine->set_valign(Gtk::Align::CENTER);
    auto* mine_label = Gtk::make_managed<Gtk::Label>("Your own colour (the glow; the background is a dark shade of it):");
    mine_label->set_xalign(0);
    mine_label->set_wrap(true);
    mine_label->set_max_width_chars(30);
    mine->append(*mine_label);
    auto* mine_line = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
    auto dialog = Gtk::ColorDialog::create();
    dialog->set_title("Your own colour");
    dialog->set_with_alpha(false);
    m_custom_button = Gtk::make_managed<Gtk::ColorDialogButton>(dialog);
    m_custom_button->set_rgba(to_rgba(col::parse_hex(m_now.custom).value_or(col::Rgb{232, 76, 166})));
    mine_line->append(*m_custom_button);
    m_custom_hex = Gtk::make_managed<Gtk::Label>(m_now.custom);
    m_custom_hex->set_selectable(true);
    m_custom_hex->add_css_class("dim-label");
    mine_line->append(*m_custom_hex);
    mine->append(*mine_line);
    top->append(*mine);
    page->append(*top);

    m_custom_button->property_rgba().signal_changed().connect([this] {
        const std::string hex = col::to_hex(from_rgba(m_custom_button->get_rgba()));
        if (hex == m_now.custom && m_now.tint == "custom") return;
        auto s = m_now;
        s.custom = hex;
        s.tint = "custom";
        choose(s);
    });

    auto* every = Gtk::make_managed<Gtk::Label>("Or one of these on every page:");
    every->set_xalign(0);
    every->add_css_class("dim-label");
    page->append(*every);
    auto* flow = Gtk::make_managed<Gtk::FlowBox>();
    flow->set_selection_mode(Gtk::SelectionMode::NONE);
    flow->set_max_children_per_line(6);
    flow->set_min_children_per_line(6);
    flow->set_row_spacing(6);
    flow->set_column_spacing(6);
    flow->set_homogeneous(true);
    for (const auto& t : col::builtin()) {
        auto [b, da] = swatch(flow, t.name, title_case(t.name), [t](const auto& cr, int w, int h) { paint_tint(cr, 0, w, h, t); });
        b->signal_clicked().connect(pick(t.name));
    }
    page->append(*flow);

    // Brightness (pmgr s055): how light or dark the background is, for any choice.
    auto* bright_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
    bright_row->set_margin_top(6);
    bright_row->append(*Gtk::make_managed<Gtk::Label>("Brightness"));
    auto* dark = Gtk::make_managed<Gtk::Label>("Darker");
    dark->add_css_class("dim-label");
    bright_row->append(*dark);
    m_scale = Gtk::make_managed<Gtk::Scale>(Gtk::Orientation::HORIZONTAL);
    m_scale->set_range(-50, 50);
    m_scale->set_increments(5, 10);
    m_scale->set_digits(0);
    m_scale->set_draw_value(false);
    m_scale->add_mark(0, Gtk::PositionType::BOTTOM, "");
    m_scale->set_hexpand(true);
    m_scale->set_value(m_now.brightness);
    m_scale->set_tooltip_text("How light or dark the background is (the middle is the colour as made)");
    bright_row->append(*m_scale);
    auto* light = Gtk::make_managed<Gtk::Label>("Lighter");
    light->add_css_class("dim-label");
    bright_row->append(*light);
    m_scale->signal_value_changed().connect([this] {
        const int v = static_cast<int>(std::lround(m_scale->get_value()));
        if (v == m_now.brightness) return;
        auto s = m_now;
        s.brightness = v;
        choose(s);
    });
    page->append(*bright_row);

    auto* reset = Gtk::make_managed<Gtk::Button>("Back to the Photos look");
    reset->set_tooltip_text("Each page its own colour, brightness in the middle");
    reset->set_halign(Gtk::Align::START);
    reset->signal_clicked().connect([this] {
        auto s = m_now;
        s.tint = col::kPages;
        s.brightness = 0;
        m_scale->set_value(0);
        choose(s);
    });
    page->append(*reset);

    set_child(*page);
    mark();
}

ColourWindow::~ColourWindow() {
    registry::remove(this);
}

void ColourWindow::choose(const col::Settings& s) {
    m_now = s;
    mark();
    if (on_pick) on_pick(m_now);
}

void ColourWindow::mark() {
    for (const auto& t : col::builtin()) remove_css_class("tint-" + t.name);
    remove_css_class("tint-custom");
    add_css_class(col::css_class(m_now, "magenta"));
    add_css_class("shade");   // the Shell's generated rule carries the brightness
    for (auto& [name, b] : m_swatches) {
        if (name == m_now.tint) b->add_css_class("chosen");
        else b->remove_css_class("chosen");
    }
    if (m_custom_hex) m_custom_hex->set_text(m_now.custom);
    if (m_custom_paint) m_custom_paint->queue_draw();
}

}  // namespace photos
