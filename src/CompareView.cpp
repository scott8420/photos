#include "CompareView.hpp"
#include "Develop.hpp"
#include "Thumbnail.hpp"
#include "ThumbCache.hpp"
#include "Log.hpp"
#include "model/Filter.hpp"
#include "model/Metadata.hpp"

#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/eventcontrollerscroll.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturedrag.h>

#include <algorithm>
#include <cmath>

// CompareView.cpp -- side by side. See the header.

namespace photos {

namespace cm = model::compare;

namespace {
constexpr double kTop = 72, kMargin = 16;   // room for the bar; the edge
}

CompareView::CompareView(std::string_view name)
    : widgets::Overlay(name),
      m_top("compare.top", Gtk::Orientation::HORIZONTAL, 8),
      m_back("compare.back"),
      m_keep("compare.keep"),
      m_fit("compare.fit"),
      m_title("compare.title"),
      m_tally("compare.tally"),
      m_zoom("compare.zoom"),
      m_hint("compare.hint") {
    add_css_class("viewer");
    add_css_class("compare");
    set_focusable(true);
    m_canvas.set_hexpand(true);
    m_canvas.set_vexpand(true);
    m_canvas.set_draw_func(sigc::mem_fun(*this, &CompareView::draw));
    set_child(m_canvas);

    m_top.add_css_class("viewer-bar");
    m_top.set_valign(Gtk::Align::START);
    for (auto [b, icon, tip] : {std::tuple{&m_back, "go-previous-symbolic", "Back to the photos  (Esc)"},
                                std::tuple{&m_fit, "zoom-fit-best-symbolic", "Fit  (Z)"}}) {
        b->set_icon_name(icon);
        b->set_tooltip_text(tip);
        b->set_has_frame(false);
        b->add_css_class("viewer-button");
        b->set_focus_on_click(false);
    }
    m_back.signal_clicked().connect([this] { if (on_close) on_close(); });
    m_fit.signal_clicked().connect([this] { m_view.fit(); update_labels(); m_canvas.queue_draw(); });
    m_keep.set_label("Keep this one");
    m_keep.set_tooltip_text("Reject the others  (K)");
    m_keep.add_css_class("suggested-action");
    m_keep.set_focus_on_click(false);
    m_keep.signal_clicked().connect([this] {
        if (!on_keep_only || m_ids.empty()) return;
        std::vector<std::string> others;
        for (std::size_t i = 0; i < m_ids.size(); ++i) if (i != m_active) others.push_back(m_ids[i]);
        on_keep_only(active(), others);
    });
    m_title.add_css_class("viewer-title");
    m_title.set_xalign(0.0f);
    m_tally.add_css_class("viewer-dim");
    m_tally.set_hexpand(true);
    m_tally.set_xalign(0.0f);
    m_zoom.add_css_class("viewer-dim");
    m_zoom.set_width_chars(6);
    m_hint.add_css_class("viewer-dim");
    m_hint.set_text("1–5 rate  ·  X reject  ·  Tab next  ·  scroll zoom");
    m_top.append(m_back);
    m_top.append(m_title);
    m_top.append(m_tally);
    m_top.append(m_hint);
    m_top.append(m_zoom);
    m_top.append(m_fit);
    m_top.append(m_keep);
    add_overlay(m_top);

    auto motion = Gtk::EventControllerMotion::create();
    motion->signal_motion().connect([this](double x, double y) { m_mx = x; m_my = y; });
    m_canvas.add_controller(motion);

    auto scroll = Gtk::EventControllerScroll::create();
    scroll->set_flags(Gtk::EventControllerScroll::Flags::VERTICAL | Gtk::EventControllerScroll::Flags::DISCRETE);
    scroll->signal_scroll().connect([this](double, double dy) {
        // About the spot under the pointer, in its pane.
        const auto ps = panes(m_canvas.get_width(), m_canvas.get_height());
        double fx = 0.5, fy = 0.5;
        if (const int i = pane_at(m_mx, m_my); i >= 0) {
            fx = (m_mx - ps[std::size_t(i)].x) / ps[std::size_t(i)].w;
            fy = (m_my - ps[std::size_t(i)].y) / ps[std::size_t(i)].h;
        }
        m_view.zoom_by(dy < 0 ? 1.25 : 0.8, fx, fy);
        update_labels();
        m_canvas.queue_draw();
        return true;
    }, false);
    m_canvas.add_controller(scroll);

    auto drag = Gtk::GestureDrag::create();
    drag->signal_drag_begin().connect([this](double x, double y) {
        m_drag_x = m_drag_y = 0;
        if (const int i = pane_at(x, y); i >= 0) set_active(std::size_t(i));
        grab_focus();
    });
    drag->signal_drag_update().connect([this](double dx, double dy) {
        const auto ps = panes(m_canvas.get_width(), m_canvas.get_height());
        if (m_active >= ps.size()) return;
        double iw = 3, ih = 2;
        if (m_active < m_pix.size() && m_pix[m_active]) { iw = m_pix[m_active]->get_width(); ih = m_pix[m_active]->get_height(); }
        const auto pl = m_view.place(ps[m_active], iw, ih);
        m_view.pan(dx - m_drag_x, dy - m_drag_y, iw * pl.scale, ih * pl.scale);
        m_drag_x = dx;
        m_drag_y = dy;
        m_canvas.queue_draw();
    });
    m_canvas.add_controller(drag);

    m_dispatch.connect([this] {
        std::vector<std::pair<std::size_t, Cairo::RefPtr<Cairo::ImageSurface>>> got;
        {
            std::lock_guard lk(m_mu);
            got.swap(m_got);
        }
        for (auto& [i, s] : got)
            if (i < m_pix.size()) m_pix[i] = s;
        m_canvas.queue_draw();
    });
}

CompareView::~CompareView() {
    {
        std::lock_guard lk(m_mu);
        ++m_generation;
    }
    if (m_worker.joinable()) {
        m_worker.request_stop();
        m_worker.join();
    }
}

void CompareView::open(std::vector<std::string> ids) {
    if (ids.size() > std::size_t(cm::kMaxPanes)) ids.resize(std::size_t(cm::kMaxPanes));
    m_ids = std::move(ids);
    m_active = 0;
    m_view.fit();
    m_pix.assign(m_ids.size(), {});
    m_open = true;
    std::vector<std::pair<std::string, model::develop::Develop>> todo;
    for (const auto& id : m_ids) {
        const auto* p = lookup ? lookup(id) : nullptr;
        todo.emplace_back(p ? p->path : std::string{}, p ? p->develop : model::develop::Develop{});
    }
    unsigned gen;
    {
        std::lock_guard lk(m_mu);
        gen = ++m_generation;
        m_got.clear();
    }
    if (m_worker.joinable()) {
        m_worker.request_stop();
        m_worker.join();
    }
    decode(std::move(todo), gen);
    update_labels();
    m_canvas.queue_draw();
    grab_focus();
    if (auto lg = log::get(log::Area::Shell)) lg->info("compare: {} photos", m_ids.size());
}

void CompareView::decode(std::vector<std::pair<std::string, model::develop::Develop>> todo, unsigned gen) {
    m_worker = std::jthread([this, todo = std::move(todo), gen](std::stop_token st) {
        for (std::size_t i = 0; i < todo.size(); ++i) {
            if (st.stop_requested()) return;
            const auto& [path, dev] = todo[i];
            if (path.empty()) continue;
            auto s = dev::load_full(path, nullptr, kSide);
            if (!s) continue;
            if (!dev.identity()) s = dev::render(s, dev);
            {
                std::lock_guard lk(m_mu);
                if (gen != m_generation) return;
                m_got.emplace_back(i, s);
            }
            m_dispatch.emit();
        }
    });
}

void CompareView::close() {
    if (!m_open) return;
    m_open = false;
    {
        std::lock_guard lk(m_mu);
        ++m_generation;
    }
    m_pix.clear();
    if (auto lg = log::get(log::Area::Shell)) lg->info("compare: closed");
}

void CompareView::refresh() {
    update_labels();
    m_canvas.queue_draw();
}

void CompareView::set_active(std::size_t i) {
    if (i >= m_ids.size()) return;
    m_active = i;
    update_labels();
    m_canvas.queue_draw();
}

void CompareView::update_labels() {
    m_title.set_text("Compare " + std::to_string(m_ids.size()) + " photos");
    int picked = 0, rejected = 0;
    for (const auto& id : m_ids)
        if (const auto* p = lookup ? lookup(id) : nullptr) {
            if (p->rating == model::meta::kRejected) ++rejected;
            else if (p->rating > 0) ++picked;
        }
    m_tally.set_text("  " + std::to_string(picked) + " picked · " + std::to_string(rejected) + " rejected");
    m_zoom.set_text(m_view.label());
}

std::vector<cm::Rect> CompareView::panes(int w, int h) const {
    auto ps = cm::layout(int(m_ids.size()), w - 2 * kMargin, h - kTop - kMargin, 10);
    for (auto& r : ps) { r.x += kMargin; r.y += kTop; }
    return ps;
}

int CompareView::pane_at(double x, double y) const {
    const auto ps = panes(m_canvas.get_width(), m_canvas.get_height());
    for (std::size_t i = 0; i < ps.size(); ++i)
        if (x >= ps[i].x && x <= ps[i].x + ps[i].w && y >= ps[i].y && y <= ps[i].y + ps[i].h) return int(i);
    return -1;
}

bool CompareView::handle_key(guint k, Gdk::ModifierType state) {
    if (!m_open) return false;
    const auto mods = state & (Gdk::ModifierType::CONTROL_MASK | Gdk::ModifierType::ALT_MASK);
    if (mods != Gdk::ModifierType{}) return false;
    const std::size_t n = m_ids.size();
    switch (k) {
    case GDK_KEY_Escape: if (on_close) on_close(); return true;
    case GDK_KEY_Tab: case GDK_KEY_Right: case GDK_KEY_Down: set_active((m_active + 1) % n); return true;
    case GDK_KEY_ISO_Left_Tab: case GDK_KEY_Left: case GDK_KEY_Up: set_active((m_active + n - 1) % n); return true;
    case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add: m_view.zoom_by(1.5); break;
    case GDK_KEY_minus: case GDK_KEY_KP_Subtract: m_view.zoom_by(1 / 1.5); break;
    case GDK_KEY_z: case GDK_KEY_Z:
        if (m_view.fitted()) m_view.zoom_by(3); else m_view.fit();
        break;
    case GDK_KEY_k: case GDK_KEY_K: m_keep.activate(); return true;
    default: {
        const bool took = on_rate_key && on_rate_key(active(), k);
        if (took) refresh();
        return took;
    }
    }
    update_labels();
    m_canvas.queue_draw();
    return true;
}

void CompareView::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    cr->set_source_rgb(0.03, 0.03, 0.05);
    cr->paint();
    if (!m_open || m_ids.empty()) return;
    const auto ps = panes(w, h);
    for (std::size_t i = 0; i < ps.size() && i < m_ids.size(); ++i) {
        const auto& r = ps[i];
        const auto* p = lookup ? lookup(m_ids[i]) : nullptr;
        cr->save();
        cr->rectangle(r.x, r.y, r.w, r.h);
        cr->set_source_rgb(0.07, 0.07, 0.10);
        cr->fill_preserve();
        cr->clip();
        // Pixels: decoded, else the thumbnail (with its edit), else the placeholder.
        auto s = i < m_pix.size() ? m_pix[i] : Cairo::RefPtr<Cairo::ImageSurface>{};
        if (!s && p) {
            if (auto* tc = ThumbCache::get(); tc && !p->path.empty()) {
                s = tc->ready(p->path);
                if (s && !p->develop.identity()) s = dev::developed(p->path + "#thumb", s, p->develop);
            }
            if (!s) s = dev::developed("#ph:" + p->id, dev::placeholder_surface(*p, 1200), p->develop);
            if (!s) s = dev::placeholder_surface(*p, 1200);
        }
        if (s) {
            // Lay out by the decoded size when known, so zoom matches across panes.
            const double iw = s->get_width(), ih = s->get_height();
            const auto pl = m_view.place(r, iw, ih);
            cr->translate(pl.x, pl.y);
            cr->scale(pl.scale, pl.scale);
            auto pat = Cairo::SurfacePattern::create(s);
            pat->set_filter(m_view.zoom() * pl.scale >= 2 ? Cairo::SurfacePattern::Filter::NEAREST
                                                          : Cairo::SurfacePattern::Filter::GOOD);
            cr->set_source(pat);
            cr->paint();
        }
        cr->restore();
        // The caption: name, stars / rejected.
        if (p) {
            std::string cap = p->name;
            if (p->rating == model::meta::kRejected) cap += "   \u00b7  rejected";
            else if (p->rating > 0) cap += "   " + model::stars_text(p->rating);
            cr->save();
            cr->select_font_face("Sans", Cairo::ToyFontFace::Slant::NORMAL, Cairo::ToyFontFace::Weight::BOLD);
            cr->set_font_size(13);
            Cairo::TextExtents te;
            cr->get_text_extents(cap, te);
            const double bx = r.x + 10, by = r.y + r.h - 34, bw = te.x_advance + 20, bh = 24;
            cr->rectangle(bx, by, bw, bh);
            cr->set_source_rgba(0, 0, 0, 0.6);
            cr->fill();
            cr->move_to(bx + 10, by + 17);
            if (p->rating == model::meta::kRejected) cr->set_source_rgb(1, 0.45, 0.45);
            else cr->set_source_rgb(1, 1, 1);
            cr->show_text(cap);
            cr->restore();
            // A rejected photo is dimmed.
            if (p->rating == model::meta::kRejected) {
                cr->rectangle(r.x, r.y, r.w, r.h);
                cr->set_source_rgba(0, 0, 0, 0.45);
                cr->fill();
            }
        }
        // The active pane: a bright frame.
        if (i == m_active) {
            cr->rectangle(r.x + 1.5, r.y + 1.5, r.w - 3, r.h - 3);
            cr->set_source_rgb(0.49, 0.83, 0.99);
            cr->set_line_width(3);
            cr->stroke();
        }
    }
}

}  // namespace photos
