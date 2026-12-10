#include "Viewer.hpp"
#include "Thumbnail.hpp"
#include "ThumbCache.hpp"
#include "Log.hpp"
#include "model/Filter.hpp"
#include "Develop.hpp"

#include <gtkmm/stringlist.h>
#include <gtkmm/separator.h>
#include <numbers>

#include <gdkmm/pixbuf.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/eventcontrollerscroll.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturedrag.h>
#include <glibmm/main.h>

#include <algorithm>
#include <cmath>

// Viewer.cpp -- the full-size viewer. See the header.

namespace photos {

namespace {

// Decode the whole file -> premultiplied ARGB32 (the ThumbCache recipe, at
// full size). Worker thread: Pixbuf only, no widgets.
bool decode(const std::string& path, std::vector<unsigned char>& out, int& w, int& h, int& stride) {
    Glib::RefPtr<Gdk::Pixbuf> pb;
    try {
        pb = Gdk::Pixbuf::create_from_file(path);
        if (auto o = pb->apply_embedded_orientation()) pb = o;
    } catch (const Glib::Error& e) {
        if (auto lg = log::get(log::Area::Io)) lg->debug("viewer: {} -- {}", path, e.what());
        return false;
    }
    if (const int big = std::max(pb->get_width(), pb->get_height()); big > Viewer::kMaxSide) {
        const double k = double(Viewer::kMaxSide) / big;
        pb = pb->scale_simple(std::max(1, int(pb->get_width() * k + 0.5)),
                              std::max(1, int(pb->get_height() * k + 0.5)), Gdk::InterpType::HYPER);
    }
    w = pb->get_width();
    h = pb->get_height();
    stride = w * 4;
    out.assign(std::size_t(stride) * std::size_t(h), 0);
    const int n = pb->get_n_channels();
    const bool alpha = pb->get_has_alpha();
    const int rs = pb->get_rowstride();
    const guint8* src = pb->get_pixels();
    for (int y = 0; y < h; ++y) {
        const guint8* s = src + std::size_t(y) * std::size_t(rs);
        auto* d = reinterpret_cast<std::uint32_t*>(out.data() + std::size_t(y) * std::size_t(stride));
        for (int x = 0; x < w; ++x, s += n) {
            const std::uint32_t a = alpha ? s[3] : 255;
            const std::uint32_t r = s[0] * a / 255, g = s[1] * a / 255, b = s[2] * a / 255;
            d[x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    return true;
}

void icon_button(Gtk::Button& b, const char* icon, const char* tip) {
    b.set_icon_name(icon);
    b.set_tooltip_text(tip);
    b.set_has_frame(false);
    b.add_css_class("viewer-button");
    b.set_focus_on_click(false);
}

}  // namespace

Viewer::Viewer(std::string_view name)
    : widgets::Overlay(name),
      m_top_reveal("viewer.top_reveal"),
      m_bottom_reveal("viewer.bottom_reveal"),
      m_prev_reveal("viewer.prev_reveal"),
      m_next_reveal("viewer.next_reveal"),
      m_top("viewer.top", Gtk::Orientation::HORIZONTAL, 6),
      m_bottom("viewer.bottom", Gtk::Orientation::HORIZONTAL, 12),
      m_back("viewer.back"),
      m_prev("viewer.prev"),
      m_next("viewer.next"),
      m_zoom_out("viewer.zoom_out"),
      m_zoom_fit("viewer.zoom_fit"),
      m_zoom_in("viewer.zoom_in"),
      m_play("viewer.play"),
      m_full("viewer.fullscreen"),
      m_title("viewer.title"),
      m_position("viewer.position"),
      m_zoom_label("viewer.zoom_label"),
      m_caption("viewer.caption"),
      m_speed("viewer.speed"),
      m_edit_button("viewer.edit"),
      m_cull_button("viewer.cull") {
    add_css_class("viewer");
    set_focusable(true);
    set_hexpand(true);
    set_vexpand(true);

    m_canvas.set_name("viewer.canvas");
    m_canvas.set_hexpand(true);
    m_canvas.set_vexpand(true);
    m_canvas.set_draw_func(sigc::mem_fun(*this, &Viewer::draw));
    set_child(m_canvas);
    build_chrome();
    build_editor();

    // Keys: the Shell hands them over (handle_key) from the window's capture
    // phase while the viewer is shown -- focus inside it is not dependable.

    // The mouse: any movement brings the chrome back.
    auto motion = Gtk::EventControllerMotion::create();
    motion->signal_motion().connect([this](double x, double y) {
        if (std::abs(x - m_last_mx) < 1 && std::abs(y - m_last_my) < 1) return;   // not a real move
        m_last_mx = x;
        m_last_my = y;
        poke_chrome();
    });
    add_controller(motion);

    // Scroll: zoom about the pointer (Ctrl not needed -- nothing here scrolls).
    auto scroll = Gtk::EventControllerScroll::create();
    scroll->set_flags(Gtk::EventControllerScroll::Flags::VERTICAL |
                      Gtk::EventControllerScroll::Flags::DISCRETE);
    scroll->signal_scroll().connect([this](double, double dy) {
        if (dy < 0) m_state.zoom_in(m_last_mx, m_last_my);
        else if (dy > 0) m_state.zoom_out(m_last_mx, m_last_my);
        changed(false);
        return true;
    }, false);
    m_canvas.add_controller(scroll);

    // Drag: pan a zoomed photo.
    // s016: in the editor a drag crops instead -- inside the box moves it,
    // outside draws a new one (to the aspect chosen).
    auto drag = Gtk::GestureDrag::create();
    drag->signal_drag_begin().connect([this](double x, double y) {
        m_drag_x = m_drag_y = 0;
        m_crop_drag = CropDrag::None;
        if (!m_editing || m_ef.w <= 0) return;
        m_cd_x = x;
        m_cd_y = y;
        m_cd_start = m_edit;
        const double cx = m_ef.x + m_edit.crop_x * m_ef.w, cy = m_ef.y + m_edit.crop_y * m_ef.h;
        const bool inside = m_edit.cropped() && x >= cx && x <= cx + m_edit.crop_w * m_ef.w &&
                            y >= cy && y <= cy + m_edit.crop_h * m_ef.h;
        m_crop_drag = inside ? CropDrag::Move : CropDrag::New;
    });
    drag->signal_drag_update().connect([this](double dx, double dy) {
        if (m_editing) {
            if (m_crop_drag == CropDrag::None || m_ef.w <= 0) return;
            auto d = m_cd_start;
            if (m_crop_drag == CropDrag::Move) {
                d.crop_x += dx / m_ef.w;
                d.crop_y += dy / m_ef.h;
            } else {
                // From the start point, clamped to the picture.
                const double x0 = std::clamp((m_cd_x - m_ef.x) / m_ef.w, 0.0, 1.0);
                const double y0 = std::clamp((m_cd_y - m_ef.y) / m_ef.h, 0.0, 1.0);
                double x1 = std::clamp((m_cd_x + dx - m_ef.x) / m_ef.w, 0.0, 1.0);
                double y1 = std::clamp((m_cd_y + dy - m_ef.y) / m_ef.h, 0.0, 1.0);
                const double ratio = aspect_ratio();
                if (ratio > 0) {   // keep the aspect: in pixels, w / h = ratio
                    double wpx = std::abs(x1 - x0) * m_ef.w, hpx = std::abs(y1 - y0) * m_ef.h;
                    if (wpx / ratio > hpx) hpx = wpx / ratio; else wpx = hpx * ratio;
                    x1 = x0 + (x1 >= x0 ? 1 : -1) * wpx / m_ef.w;
                    y1 = y0 + (y1 >= y0 ? 1 : -1) * hpx / m_ef.h;
                }
                d.crop_x = std::min(x0, x1);
                d.crop_y = std::min(y0, y1);
                d.crop_w = std::abs(x1 - x0);
                d.crop_h = std::abs(y1 - y0);
                if (d.crop_w < model::develop::kMinCrop || d.crop_h < model::develop::kMinCrop) return;
            }
            m_edit = model::develop::clamped(d);
            edit_changed();
            return;
        }
        m_state.pan(dx - m_drag_x, dy - m_drag_y);
        m_drag_x = dx;
        m_drag_y = dy;
        m_canvas.queue_draw();
        update_labels();
    });
    m_canvas.add_controller(drag);

    // Double-click: fit <-> 100 % at that point.
    auto click = Gtk::GestureClick::create();
    click->signal_pressed().connect([this](int n, double x, double y) {
        grab_focus();
        if (n != 2 || m_editing) return;
        if (m_state.fitted()) m_state.zoom_by(1.0 / m_state.scale(), x, y);
        else m_state.fit();
        changed(false);
    });
    m_canvas.add_controller(click);

    m_dispatch.connect(sigc::mem_fun(*this, &Viewer::deliver));
    m_worker = std::jthread([this] { work(); });
}

Viewer::~Viewer() {
    {
        std::lock_guard lk(m_mu);
        m_stop = true;
        m_queue.clear();
    }
    m_cv.notify_all();
    if (m_worker.joinable()) m_worker.join();
    m_hide_timer.disconnect();
    m_slide_timer.disconnect();
    m_fade_tick.disconnect();
}

void Viewer::build_chrome() {
    // Top bar: back | title + position | zoom - fit + | play, speed | full screen.
    m_top.add_css_class("viewer-bar");
    icon_button(m_back, "go-previous-symbolic", "Back to the photos  (Esc)");
    m_back.signal_clicked().connect([this] { if (on_close) on_close(); });
    m_title.add_css_class("viewer-title");
    m_title.set_ellipsize(Pango::EllipsizeMode::MIDDLE);
    m_title.set_hexpand(true);
    m_title.set_xalign(0.0f);
    m_position.add_css_class("viewer-dim");
    icon_button(m_zoom_out, "zoom-out-symbolic", "Zoom out  (−)");
    icon_button(m_zoom_fit, "zoom-fit-best-symbolic", "Fit / actual size  (Z)");
    icon_button(m_zoom_in, "zoom-in-symbolic", "Zoom in  (+)");
    m_zoom_out.signal_clicked().connect([this] { m_state.zoom_out(); changed(false); });
    m_zoom_in.signal_clicked().connect([this] { m_state.zoom_in(); changed(false); });
    m_zoom_fit.signal_clicked().connect([this] {
        if (m_state.fitted()) m_state.actual_size(); else m_state.fit();
        changed(false);
    });
    m_zoom_label.add_css_class("viewer-dim");
    m_zoom_label.set_width_chars(6);
    icon_button(m_play, "media-playback-start-symbolic", "Slideshow  (Space)");
    m_play.signal_clicked().connect([this] { set_playing(!m_state.playing()); });
    m_speed.add_css_class("viewer-dim");
    m_speed.set_tooltip_text("Seconds per photo  ([ slower, ] faster)");
    icon_button(m_full, "view-fullscreen-symbolic", "Full screen  (F11)");
    m_full.signal_clicked().connect([this] { if (on_fullscreen) on_fullscreen(!m_full_shown); });
    m_top.append(m_back);
    m_top.append(m_title);
    m_top.append(m_position);
    m_top.append(m_zoom_out);
    m_top.append(m_zoom_label);
    m_top.append(m_zoom_in);
    m_top.append(m_zoom_fit);
    icon_button(m_edit_button, "document-edit-symbolic", "Edit  (E) -- the file is never changed");
    m_edit_button.signal_clicked().connect([this] { if (m_editing) end_edit(true); else begin_edit(); });
    m_top.append(m_edit_button);
    icon_button(m_cull_button, "media-seek-forward-symbolic", "Cull: move on after each rating  (A)");
    m_cull_button.signal_clicked().connect([this] { set_cull(!m_cull); });
    m_top.append(m_cull_button);
    m_top.append(m_play);
    m_top.append(m_speed);
    m_top.append(m_full);
    m_top_reveal.set_child(m_top);
    m_top_reveal.set_transition_type(Gtk::RevealerTransitionType::CROSSFADE);
    m_top_reveal.set_valign(Gtk::Align::START);
    m_top_reveal.set_reveal_child(true);

    // Bottom: the caption (date, camera, size, place).
    m_bottom.add_css_class("viewer-caption-bar");
    m_caption.add_css_class("viewer-caption");
    m_caption.set_ellipsize(Pango::EllipsizeMode::END);
    m_bottom.append(m_caption);
    m_bottom_reveal.set_child(m_bottom);
    m_bottom_reveal.set_transition_type(Gtk::RevealerTransitionType::CROSSFADE);
    m_bottom_reveal.set_valign(Gtk::Align::END);
    m_bottom_reveal.set_halign(Gtk::Align::CENTER);
    m_bottom_reveal.set_reveal_child(true);

    // Side arrows: big round buttons.
    for (auto [b, r, icon, tip, align] :
         {std::tuple{&m_prev, &m_prev_reveal, "go-previous-symbolic", "Previous  (←)", Gtk::Align::START},
          std::tuple{&m_next, &m_next_reveal, "go-next-symbolic", "Next  (→)", Gtk::Align::END}}) {
        icon_button(*b, icon, tip);
        b->add_css_class("viewer-arrow");
        r->set_child(*b);
        r->set_transition_type(Gtk::RevealerTransitionType::CROSSFADE);
        r->set_halign(align);
        r->set_valign(Gtk::Align::CENTER);
        r->set_reveal_child(true);
        r->set_can_target(true);
    }
    m_prev.signal_clicked().connect([this] { step(false); });
    m_next.signal_clicked().connect([this] { step(true); });

    add_overlay(m_top_reveal);
    add_overlay(m_bottom_reveal);
    add_overlay(m_prev_reveal);
    add_overlay(m_next_reveal);
}

// ── opening and closing ─────────────────────────────────────────────────────

void Viewer::open(std::vector<std::string> ids, int start, bool play) {
    m_state.open(std::move(ids), start);
    m_open = true;
    m_fade_from.reset();
    m_fade = 1.0;
    set_chrome(true);
    changed(true);
    set_playing(play && m_state.size() > 1);
    poke_chrome();
    grab_focus();
    if (auto lg = log::get(log::Area::Shell))
        lg->info("viewer: open {} at {}{}", m_state.size(), m_state.index(), play ? " (slideshow)" : "");
}

void Viewer::close() {
    if (!m_open) return;
    m_open = false;
    set_playing(false);
    m_hide_timer.disconnect();
    m_fade_tick.disconnect();
    m_fade_from.reset();
    set_cursor("");
    {
        std::lock_guard lk(m_mu);
        m_queue.clear();
    }
    m_mem.clear();   // a 24 MP photo is ~100 MB: don't keep them once the viewer is shut
    if (auto lg = log::get(log::Area::Shell)) lg->info("viewer: closed");
}

void Viewer::library_changed(const std::vector<std::string>& ids_now) {
    if (!m_open) return;
    const std::string before = m_state.current();
    m_state.keep_only(ids_now);
    m_failed.clear();
    if (m_state.empty()) { if (on_close) on_close(); return; }
    changed(m_state.current() != before);
}

void Viewer::set_fullscreen_shown(bool on) {
    m_full_shown = on;
    m_full.set_icon_name(on ? "view-restore-symbolic" : "view-fullscreen-symbolic");
    m_full.set_tooltip_text(on ? "Leave full screen  (F11)" : "Full screen  (F11)");
}

// ── keys ────────────────────────────────────────────────────────────────────

bool Viewer::on_key(guint k, Gdk::ModifierType state) {
    if (!m_open) return false;
    const auto mods = state & (Gdk::ModifierType::CONTROL_MASK | Gdk::ModifierType::ALT_MASK |
                               Gdk::ModifierType::SHIFT_MASK);
    // s009: Ctrl+0 fit, Ctrl+1 100 % (0-5 rate the photo now, as in the grid).
    if (mods == Gdk::ModifierType::CONTROL_MASK) {
        if (k == GDK_KEY_0 || k == GDK_KEY_KP_0) { m_state.fit(); changed(false); return true; }
        if (k == GDK_KEY_1 || k == GDK_KEY_KP_1) { m_state.actual_size(); changed(false); return true; }
        return false;   // Ctrl+Q, Ctrl+I ... go on to the window
    }
    const bool plain = (mods & ~Gdk::ModifierType::SHIFT_MASK) == Gdk::ModifierType{};
    if (!plain) return false;
    // s016: the editor has the keys while it is open.
    if (m_editing) {
        switch (k) {
        case GDK_KEY_Escape: end_edit(false); return true;
        case GDK_KEY_Return: case GDK_KEY_KP_Enter: case GDK_KEY_e: case GDK_KEY_E: end_edit(true); return true;
        case GDK_KEY_r: edit_rotate(1); return true;
        case GDK_KEY_R: edit_rotate(-1); return true;
        default: return false;   // the panel's own controls (Tab, arrows on a slider)
        }
    }
    if (k == GDK_KEY_e || k == GDK_KEY_E) { begin_edit(); return true; }
    if (k == GDK_KEY_r || k == GDK_KEY_R) {
        if (on_rotate && !m_state.current().empty()) on_rotate(m_state.current(), k == GDK_KEY_r ? 1 : -1);
        return true;
    }
    bool photo = false, view = false;
    switch (k) {
    case GDK_KEY_Escape:
        if (m_state.playing()) { set_playing(false); return true; }
        if (on_close) on_close();
        return true;
    case GDK_KEY_Right: case GDK_KEY_Page_Down: case GDK_KEY_KP_Right:
        step(true); return true;
    case GDK_KEY_Left: case GDK_KEY_Page_Up: case GDK_KEY_KP_Left: case GDK_KEY_BackSpace:
        step(false); return true;
    case GDK_KEY_Home: photo = m_state.first(); break;
    case GDK_KEY_End:  photo = m_state.last(); break;
    case GDK_KEY_space: set_playing(!m_state.playing()); return true;
    case GDK_KEY_Delete: case GDK_KEY_KP_Delete:   // s011
        set_playing(false);
        if (on_delete) on_delete();
        return true;
    case GDK_KEY_bracketleft:  m_state.slower(); arm_slideshow(); update_labels(); return true;
    case GDK_KEY_bracketright: m_state.faster(); arm_slideshow(); update_labels(); return true;
    case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add:
        m_state.zoom_in(); view = true; break;
    case GDK_KEY_minus: case GDK_KEY_KP_Subtract:
        m_state.zoom_out(); view = true; break;
    case GDK_KEY_z: case GDK_KEY_Z:   // fit <-> 100 %, like the double-click
        if (m_state.fitted()) m_state.actual_size(); else m_state.fit();
        view = true; break;
    case GDK_KEY_F11: case GDK_KEY_f:
        if (on_fullscreen) on_fullscreen(!m_full_shown);
        return true;
    case GDK_KEY_Up:    m_state.pan(0, 80);  view = true; break;
    case GDK_KEY_Down:  m_state.pan(0, -80); view = true; break;
    case GDK_KEY_a: case GDK_KEY_A: set_cull(!m_cull); return true;   // s017
    default: {
        const bool took = on_rate_key ? on_rate_key(k) : false;
        if (took && m_cull) {   // s017: on to the next one (a beat later, to see the badge)
            Glib::signal_timeout().connect_once([this] { if (m_open && m_cull) step(true); }, 180);
        }
        return took;
    }
    }
    if (photo || view) changed(photo);
    return true;
}

void Viewer::set_cull(bool on) {
    m_cull = on;
    if (on) m_cull_button.add_css_class("on"); else m_cull_button.remove_css_class("on");
    update_labels();
}

void Viewer::step(bool forward) {
    const bool moved = forward ? m_state.next() : m_state.prev();
    if (moved) changed(true);
    if (m_state.playing()) arm_slideshow();   // a manual step restarts the clock
}

// ── slideshow ───────────────────────────────────────────────────────────────

void Viewer::set_playing(bool on) {
    m_state.set_playing(on);
    m_play.set_icon_name(on ? "media-playback-pause-symbolic" : "media-playback-start-symbolic");
    m_play.set_tooltip_text(on ? "Pause the slideshow  (Space)" : "Slideshow  (Space)");
    arm_slideshow();
    update_labels();
    if (on) poke_chrome();
}

void Viewer::arm_slideshow() {
    m_slide_timer.disconnect();
    if (!m_state.playing()) return;
    m_slide_timer = Glib::signal_timeout().connect([this] {
        // Fade from what is on screen now.
        const std::string from = m_state.current();
        auto s = shown(from);
        if (m_state.advance()) {
            m_fade_from = s;
            m_fade_from_id = from;
            start_fade();
            changed(true);
        }
        return true;
    }, unsigned(m_state.seconds()) * 1000u);
}

void Viewer::start_fade() {
    m_fade = 0.0;
    m_fade_start = g_get_monotonic_time();
    m_fade_tick.disconnect();
    m_fade_tick = Glib::signal_timeout().connect([this] {
        const double t = double(g_get_monotonic_time() - m_fade_start) / (kFadeMs * 1000.0);
        m_fade = std::clamp(t, 0.0, 1.0);
        m_canvas.queue_draw();
        if (m_fade >= 1.0) { m_fade_from.reset(); return false; }
        return true;
    }, 16);
}

// ── chrome ──────────────────────────────────────────────────────────────────

void Viewer::set_chrome(bool shown) {
    if (m_editing) shown = true;   // s016: the editor keeps its bar
    if (m_chrome == shown) return;
    m_chrome = shown;
    for (auto* r : {&m_top_reveal, &m_bottom_reveal, &m_prev_reveal, &m_next_reveal})
        r->set_reveal_child(shown && !(m_editing && r != &m_top_reveal));
    set_cursor(shown ? "" : "none");
}

void Viewer::poke_chrome() {
    if (!m_open) return;
    set_chrome(true);
    m_hide_timer.disconnect();
    m_hide_timer = Glib::signal_timeout().connect([this] {
        set_chrome(false);
        return false;
    }, kHideMs);
}

void Viewer::changed(bool photo_changed) {
    if (photo_changed) {
        const auto path = path_of(m_state.current());
        auto s = shown(m_state.current());
        if (s) m_state.set_image(s->get_width(), s->get_height());
        else if (const auto* p = lookup ? lookup(m_state.current()) : nullptr) {
            const auto o = model::develop::out_size(p->width, p->height, p->develop);   // s016
            m_state.set_image(int(o.w), int(o.h));   // until the pixels come
        }
        // Decode: this one first, then the ones the arrow keys go to next.
        std::vector<std::string> want_paths;
        if (!s) want_paths.push_back(path);
        for (const auto& id : m_state.neighbours()) want_paths.push_back(path_of(id));
        want(want_paths);
        if (on_current) on_current(m_state.current());
    }
    m_canvas.queue_draw();
    update_labels();
}

void Viewer::update_labels() {
    const auto* p = lookup ? lookup(m_state.current()) : nullptr;
    if (!p) {
        m_title.set_text("");
        m_caption.set_text("");
    } else {
        m_title.set_text(p->title.empty() ? p->name : p->title);
        std::string cap = model::pretty_date(p->taken);
        auto add = [&cap](const std::string& s) {
            if (s.empty()) return;
            if (!cap.empty()) cap += "   ·   ";
            cap += s;
        };
        if (p->width > 0 && p->height > 0)
            add(std::to_string(p->width) + " × " + std::to_string(p->height));
        add(p->exif.camera);
        add(p->place);
        if (p->rating < 0) add("\u2715 rejected");          // s009
        else if (p->rating > 0) add(model::stars_text(p->rating));
        if (m_cull && describe_walk) add(describe_walk(m_state.ids()));   // s017
        m_caption.set_text(cap);
    }
    m_position.set_text(m_state.position());
    m_zoom_label.set_text(m_state.zoom_label());
    m_speed.set_text(std::to_string(m_state.seconds()) + " s");
    m_speed.set_visible(m_state.playing());
    m_prev.set_sensitive(m_state.index() > 0);
    m_next.set_sensitive(m_state.index() + 1 < m_state.size());
}

// ── painting ────────────────────────────────────────────────────────────────

void Viewer::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    m_state.set_viewport(w, h);
    // The backdrop: near black, a faint glow in the middle (the look's dark).
    auto bg = Cairo::RadialGradient::create(w / 2.0, h / 2.0, 0, w / 2.0, h / 2.0, std::max(w, h) * 0.75);
    bg->add_color_stop_rgb(0, 0.10, 0.09, 0.13);
    bg->add_color_stop_rgb(1, 0.02, 0.02, 0.03);
    cr->set_source(bg);
    cr->paint();
    if (m_state.empty()) return;

    // The photo before, fading out (slideshow), fitted on its own.
    if (m_fade_from && m_fade < 1.0) {
        const double sw = m_fade_from->get_width(), sh = m_fade_from->get_height();
        const double k = std::min({1.0, w / sw, h / sh});
        cr->save();
        cr->translate((w - sw * k) / 2, (h - sh * k) / 2);
        cr->scale(k, k);
        auto pat = Cairo::SurfacePattern::create(m_fade_from);
        pat->set_filter(Cairo::SurfacePattern::Filter::GOOD);
        cr->set_source(pat);
        cr->paint_with_alpha(1.0 - m_fade);
        cr->restore();
    }
    const double alpha = m_fade_from ? m_fade : 1.0;

    if (m_editing) { draw_edit(cr, w, h); return; }   // s016
    const std::string& id = m_state.current();
    const auto* p = lookup ? lookup(id) : nullptr;
    const auto path = path_of(id);
    auto s = shown(id);
    if (s && (s->get_width() != 0)) m_state.set_image(s->get_width(), s->get_height());

    const double k = m_state.scale();
    const double ox = m_state.origin_x(), oy = m_state.origin_y();

    // Stand-ins until the pixels arrive: the grid's thumbnail, else the placeholder.
    Cairo::RefPtr<Cairo::ImageSurface> src = s;
    double iw = 0, ih = 0;
    if (src) { iw = src->get_width(); ih = src->get_height(); }
    else if (auto* tc = ThumbCache::get(); tc && !path.empty()) {
        src = tc->ready(path);
        if (src && p && !p->develop.identity()) src = dev::developed(path + "#thumb", src, p->develop);
    }
    if (!src && p && !p->develop.identity())   // s016: a fixture's edit shows on its placeholder
        src = dev::developed("#ph:" + p->id, dev::placeholder_surface(*p, 1600), p->develop);
    // The frame the photo occupies on screen.
    double fw = 0, fh = 0;
    if (s) { fw = iw * k; fh = ih * k; }
    else if (p && p->width > 0 && p->height > 0) {
        const auto o = model::develop::out_size(p->width, p->height, p->develop);   // s016
        fw = o.w * k; fh = o.h * k;
    }
    else if (src) {   // no size known: fit the stand-in
        const double sk = std::min(w / double(src->get_width()), h / double(src->get_height()));
        fw = src->get_width() * sk; fh = src->get_height() * sk;
    }
    const double fx = (s || (p && p->width > 0)) ? ox : (w - fw) / 2;
    const double fy = (s || (p && p->width > 0)) ? oy : (h - fh) / 2;
    if (fw <= 0 || fh <= 0) return;

    cr->save();
    cr->rectangle(fx, fy, fw, fh);
    cr->clip();
    if (src) {
        cr->translate(fx, fy);
        cr->scale(fw / src->get_width(), fh / src->get_height());
        auto pat = Cairo::SurfacePattern::create(src);
        // Big zoom: crisp pixels (you are inspecting); otherwise smooth.
        pat->set_filter(s && k >= 2.0 ? Cairo::SurfacePattern::Filter::NEAREST
                                      : Cairo::SurfacePattern::Filter::GOOD);
        cr->set_source(pat);
        cr->paint_with_alpha(alpha);
    } else if (p) {
        cr->push_group();
        paint_placeholder(cr, *p, fx, fy, fw, fh);
        cr->pop_group_to_source();
        cr->paint_with_alpha(alpha);
    }
    cr->restore();
}

// ── pixels ──────────────────────────────────────────────────────────────────

std::string Viewer::path_of(const std::string& id) const {
    const auto* p = lookup ? lookup(id) : nullptr;
    return p ? p->path : std::string{};
}

Cairo::RefPtr<Cairo::ImageSurface> Viewer::surface_for(const std::string& path) {
    if (path.empty()) return {};
    for (auto it = m_mem.begin(); it != m_mem.end(); ++it) {
        if (it->first != path) continue;
        auto e = *it;   // most recently used goes to the back
        m_mem.erase(it);
        m_mem.push_back(e);
        return e.second;
    }
    return {};
}

Cairo::RefPtr<Cairo::ImageSurface> Viewer::shown(const std::string& id) {
    const auto* p = lookup ? lookup(id) : nullptr;
    if (!p) return {};
    auto s = surface_for(p->path);
    if (!s || p->develop.identity()) return s;
    return dev::developed(p->path + "#view", s, p->develop, kMaxSide);
}

void Viewer::forget(const std::string& path) {
    std::erase_if(m_mem, [&](const auto& e) { return e.first == path; });
    std::erase(m_failed, path);
    if (m_open && path_of(m_state.current()) == path) changed(true);
}

void Viewer::want(const std::vector<std::string>& paths) {
    {
        std::lock_guard lk(m_mu);
        m_queue.clear();   // what scrolled past is no longer wanted
        for (const auto& p : paths) {
            if (p.empty()) continue;
            if (std::find(m_failed.begin(), m_failed.end(), p) != m_failed.end()) continue;
            if (std::any_of(m_mem.begin(), m_mem.end(), [&](const auto& e) { return e.first == p; })) continue;
            if (std::find(m_queue.begin(), m_queue.end(), p) == m_queue.end()) m_queue.push_back(p);
        }
    }
    m_cv.notify_one();
}

void Viewer::work() {
    for (;;) {
        std::string path;
        {
            std::unique_lock lk(m_mu);
            m_cv.wait(lk, [this] { return m_stop || !m_queue.empty(); });
            if (m_stop) return;
            path = m_queue.front();
            m_queue.pop_front();
        }
        Result r;
        r.path = path;
        r.ok = decode(path, r.argb, r.w, r.h, r.stride);
        {
            std::lock_guard lk(m_mu);
            if (m_stop) return;
            m_done.push_back(std::move(r));
        }
        m_dispatch.emit();
    }
}

void Viewer::deliver() {
    std::deque<Result> got;
    {
        std::lock_guard lk(m_mu);
        got.swap(m_done);
    }
    bool repaint = false;
    const std::string cur = path_of(m_state.current());
    for (auto& r : got) {
        if (!m_open) continue;
        if (!r.ok) {
            m_failed.push_back(r.path);
            repaint |= r.path == cur;
            continue;
        }
        auto s = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, r.w, r.h);
        s->flush();
        const int ds = s->get_stride();
        unsigned char* d = s->get_data();
        for (int y = 0; y < r.h; ++y)
            std::copy_n(r.argb.data() + std::size_t(y) * std::size_t(r.stride), std::size_t(r.stride),
                        d + std::size_t(y) * std::size_t(ds));
        s->mark_dirty();
        m_mem.emplace_back(r.path, s);
        while (m_mem.size() > kKeep) {
            // Never evict the one on screen.
            auto victim = std::find_if(m_mem.begin(), m_mem.end(), [&](const auto& e) { return e.first != cur; });
            if (victim == m_mem.end()) break;
            m_mem.erase(victim);
        }
        if (r.path == cur) {
            if (auto sh = shown(m_state.current())) m_state.set_image(sh->get_width(), sh->get_height());
            repaint = true;
        }
    }
    if (repaint) {
        m_canvas.queue_draw();
        update_labels();
    }
}

// ── s016: the editor ────────────────────────────────────────────────────────

namespace {
struct AspectChoice { const char* label; double ratio; };   // ratio 0 free, -1 the picture's own
const AspectChoice kAspects[] = {
    {"Free", 0}, {"Original", -1}, {"Square", 1}, {"4 : 3", 4.0 / 3}, {"3 : 2", 1.5},
    {"16 : 9", 16.0 / 9}, {"5 : 4", 1.25},
};
struct SliderSpec { const char* name; double lo, hi, step; const char* tip; };
const SliderSpec kSpecs[] = {
    {"Straighten", -model::develop::kMaxStraighten, model::develop::kMaxStraighten, 0.1, "Level the horizon (degrees)"},
    {"Exposure",   -100, 100, 1, "Lighter / darker (±2 stops)"},
    {"Contrast",   -100, 100, 1, "Flatter / punchier"},
    {"Saturation", -100, 100, 1, "-100 = black and white"},
    {"Warmth",     -100, 100, 1, "Cooler (blue) / warmer (amber)"},
};
}  // namespace

void Viewer::build_editor() {
    m_edit_box.add_css_class("edit-panel");
    m_edit_box.set_size_request(kPanel, -1);
    auto title = Gtk::make_managed<Gtk::Label>("Edit");
    title->add_css_class("edit-title");
    title->set_xalign(0.0f);
    auto note = Gtk::make_managed<Gtk::Label>("The file is never changed — Reset brings the original back");
    note->add_css_class("edit-note");
    note->set_xalign(0.0f);
    note->set_wrap(true);
    m_edit_box.append(*title);
    m_edit_box.append(*note);

    // Rotate / flip.
    auto turns = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    auto mk = [&](const char* icon, const char* tip, std::function<void()> act) {
        auto b = Gtk::make_managed<Gtk::Button>();
        b->set_icon_name(icon);
        b->set_tooltip_text(tip);
        b->add_css_class("edit-tool");
        b->set_focus_on_click(false);
        b->signal_clicked().connect(std::move(act));
        turns->append(*b);
    };
    mk("object-rotate-left-symbolic", "Rotate left  (Shift+R)", [this] { edit_rotate(-1); });
    mk("object-rotate-right-symbolic", "Rotate right  (R)", [this] { edit_rotate(1); });
    mk("object-flip-horizontal-symbolic", "Flip left ↔ right", [this] {
        m_edit.flip = !m_edit.flip;
        m_edit.crop_x = 1 - m_edit.crop_x - m_edit.crop_w;   // the box flips with it
        m_edit = model::develop::clamped(m_edit);
        edit_changed();
    });
    m_edit_box.append(*turns);

    // Crop: a shape, then drag on the photo.
    auto crop_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto crop_l = Gtk::make_managed<Gtk::Label>("Crop");
    crop_l->add_css_class("edit-label");
    crop_l->set_hexpand(true);
    crop_l->set_xalign(0.0f);
    auto names = Gtk::StringList::create({});
    for (const auto& a : kAspects) names->append(a.label);
    m_aspect.set_model(names);
    m_aspect.set_name("viewer.edit.aspect");
    m_aspect.set_tooltip_text("The crop's shape (turns to portrait on a portrait photo)");
    m_aspect.property_selected().signal_changed().connect([this] { if (!m_syncing) apply_aspect(); });
    auto uncrop = Gtk::make_managed<Gtk::Button>();
    uncrop->set_icon_name("edit-clear-symbolic");
    uncrop->set_tooltip_text("No crop");
    uncrop->add_css_class("edit-tool");
    uncrop->signal_clicked().connect([this] {
        m_edit.crop_x = m_edit.crop_y = 0;
        m_edit.crop_w = m_edit.crop_h = 1;
        m_syncing = true;
        m_aspect.set_selected(0);
        m_syncing = false;
        edit_changed();
    });
    crop_row->append(*crop_l);
    crop_row->append(m_aspect);
    crop_row->append(*uncrop);
    m_edit_box.append(*crop_row);
    auto hint = Gtk::make_managed<Gtk::Label>("Drag on the photo to crop; drag inside the box to move it");
    hint->add_css_class("edit-note");
    hint->set_xalign(0.0f);
    hint->set_wrap(true);
    m_edit_box.append(*hint);

    // The sliders.
    for (int i = 0; i < kSliders; ++i) {
        const auto& sp = kSpecs[i];
        auto head = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
        auto l = Gtk::make_managed<Gtk::Label>(sp.name);
        l->add_css_class("edit-label");
        l->set_hexpand(true);
        l->set_xalign(0.0f);
        m_slider_value[i].add_css_class("edit-value");
        head->append(*l);
        head->append(m_slider_value[i]);
        m_edit_box.append(*head);
        auto& sl = m_slider[i];
        sl.set_orientation(Gtk::Orientation::HORIZONTAL);
        sl.set_name(std::string("viewer.edit.") + sp.name);
        sl.set_range(sp.lo, sp.hi);
        sl.set_increments(sp.step, sp.step * 10);
        sl.set_digits(sp.step < 1 ? 1 : 0);
        sl.set_draw_value(false);
        sl.set_tooltip_text(std::string(sp.tip) + "  (double-click the number: back to 0)");
        sl.add_css_class("edit-slider");
        sl.signal_value_changed().connect([this, i] {
            if (m_syncing) return;
            const double v = m_slider[i].get_value();
            switch (i) {
            case 0: m_edit.straighten = v; break;
            case 1: m_edit.exposure = int(std::lround(v)); break;
            case 2: m_edit.contrast = int(std::lround(v)); break;
            case 3: m_edit.saturation = int(std::lround(v)); break;
            case 4: m_edit.warmth = int(std::lround(v)); break;
            }
            m_edit = model::develop::clamped(m_edit);
            edit_changed();
        });
        auto zero = Gtk::GestureClick::create();
        zero->signal_pressed().connect([this, i](int n, double, double) { if (n == 2) m_slider[i].set_value(0); });
        m_slider_value[i].add_controller(zero);
        m_edit_box.append(sl);
    }

    // Reset / Cancel / Done.
    auto buttons = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    buttons->set_margin_top(6);
    auto reset = Gtk::make_managed<Gtk::Button>("Reset");
    reset->set_tooltip_text("Back to the original (still needs Done)");
    reset->signal_clicked().connect([this] {
        m_edit = {};
        sync_editor();
        edit_changed();
    });
    auto cancel = Gtk::make_managed<Gtk::Button>("Cancel");
    cancel->set_tooltip_text("Leave without changing anything  (Esc)");
    cancel->signal_clicked().connect([this] { end_edit(false); });
    auto done = Gtk::make_managed<Gtk::Button>("Done");
    done->set_name("viewer.edit.done");
    done->add_css_class("suggested-action");
    done->set_tooltip_text("Keep this edit  (Enter) -- Ctrl+Z undoes it");
    done->signal_clicked().connect([this] { end_edit(true); });
    reset->set_hexpand(true);
    reset->set_halign(Gtk::Align::START);
    buttons->append(*reset);
    buttons->append(*cancel);
    buttons->append(*done);
    m_edit_box.append(*buttons);

    m_edit_box.append(*Gtk::make_managed<Gtk::Separator>(Gtk::Orientation::HORIZONTAL));
    auto copy = Gtk::make_managed<Gtk::Button>("Save as a new photo…");
    copy->set_tooltip_text("Keep this edit, and write the edited picture as a new JPEG beside the original");
    copy->signal_clicked().connect([this] {
        const auto id = m_edit_id;
        end_edit(true);
        if (on_save_copy) on_save_copy(id);
    });
    auto klimt = Gtk::make_managed<Gtk::Button>("Edit in Klimt…");
    klimt->set_tooltip_text("Open a copy of the original in Klimt (the original is never touched)");
    klimt->signal_clicked().connect([this] {
        const auto id = m_edit_id;
        end_edit(false);
        if (on_klimt) on_klimt(id);
    });
    for (auto* b : {copy, klimt}) b->add_css_class("edit-wide");
    m_edit_box.append(*copy);
    m_edit_box.append(*klimt);

    m_edit_scroll.set_child(m_edit_box);
    m_edit_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_edit_scroll.set_propagate_natural_height(true);
    m_edit_scroll.add_css_class("edit-scroll");
    m_edit_reveal.set_child(m_edit_scroll);
    m_edit_reveal.set_transition_type(Gtk::RevealerTransitionType::SLIDE_LEFT);
    m_edit_reveal.set_halign(Gtk::Align::END);
    m_edit_reveal.set_valign(Gtk::Align::START);
    m_edit_reveal.set_margin_top(64);
    m_edit_reveal.set_margin_bottom(12);
    m_edit_reveal.set_margin_end(16);
    m_edit_reveal.set_reveal_child(false);
    m_edit_reveal.set_visible(false);
    add_overlay(m_edit_reveal);
}

void Viewer::begin_edit() {
    if (!m_open || m_editing) return;
    const auto* p = lookup ? lookup(m_state.current()) : nullptr;
    if (!p) return;
    set_playing(false);
    m_editing = true;
    m_edit_id = p->id;
    m_edit = m_edit_start = p->develop;
    m_pre.reset();
    m_pre_src = nullptr;
    sync_editor();
    m_edit_reveal.set_visible(true);
    m_edit_reveal.set_reveal_child(true);
    set_chrome(true);
    for (auto* r : {&m_bottom_reveal, &m_prev_reveal, &m_next_reveal}) r->set_reveal_child(false);
    m_edit_button.add_css_class("on");
    m_canvas.queue_draw();
    if (auto lg = log::get(log::Area::Shell)) lg->info("edit: open {}", p->name);
}

void Viewer::end_edit(bool keep) {
    if (!m_editing) return;
    m_editing = false;
    m_crop_drag = CropDrag::None;
    m_edit_reveal.set_reveal_child(false);
    m_edit_reveal.set_visible(false);
    m_edit_button.remove_css_class("on");
    m_pre.reset();
    const auto d = model::develop::clamped(m_edit);
    if (keep && d != m_edit_start && on_develop) on_develop(m_edit_id, d);
    if (auto lg = log::get(log::Area::Shell))
        lg->info("edit: {} ({})", keep ? "done" : "cancelled", model::develop::to_text(d));
    m_chrome = false;   // force the chrome back as it was
    set_chrome(true);
    changed(true);
    poke_chrome();
}

void Viewer::edit_rotate(int q) {
    auto& d = m_edit;
    d.turns += q;
    const int steps = ((q % 4) + 4) % 4;
    for (int i = 0; i < steps; ++i) {   // the crop box turns with the picture
        const double x = d.crop_x, y = d.crop_y, w = d.crop_w, h = d.crop_h;
        d.crop_x = 1 - y - h; d.crop_y = x; d.crop_w = h; d.crop_h = w;
    }
    d = model::develop::clamped(d);
    edit_changed();
}

model::develop::Size Viewer::edit_picture() const {
    const auto* p = lookup ? lookup(m_edit_id) : nullptr;
    double w = p ? p->width : 3, h = p ? p->height : 2;
    if (p) {
        for (const auto& e : m_mem)
            if (e.first == p->path) { w = e.second->get_width(); h = e.second->get_height(); }
    }
    if (w <= 0 || h <= 0) { w = 3; h = 2; }
    return model::develop::turned(w, h, m_edit);
}

double Viewer::aspect_ratio() const {
    const auto i = m_aspect.get_selected();
    if (i >= std::size(kAspects)) return 0;
    double r = kAspects[i].ratio;
    const auto pic = edit_picture();
    if (r < 0) return pic.w / pic.h;
    if (r > 0 && pic.h > pic.w) r = 1 / r;   // a portrait photo: a portrait crop
    return r;
}

void Viewer::apply_aspect() {
    const double r = aspect_ratio();
    if (r == 0) return;   // Free: keep the box, drag freely
    model::develop::fit_crop(m_edit, edit_picture(), r);
    edit_changed();
}

void Viewer::sync_editor() {
    m_syncing = true;
    const double v[kSliders] = {m_edit.straighten, double(m_edit.exposure), double(m_edit.contrast),
                                double(m_edit.saturation), double(m_edit.warmth)};
    for (int i = 0; i < kSliders; ++i) {
        m_slider[i].set_value(v[i]);
        char buf[16];
        if (i == 0) std::snprintf(buf, sizeof buf, "%+.1f°", v[i]);
        else std::snprintf(buf, sizeof buf, "%+d", int(v[i]));
        m_slider_value[i].set_text(v[i] == 0 ? (i == 0 ? "0°" : "0") : buf);
    }
    if (!m_edit.cropped()) m_aspect.set_selected(0);
    m_syncing = false;
}

void Viewer::edit_changed() {
    sync_editor();
    m_canvas.queue_draw();
}

void Viewer::draw_edit(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    const auto* p = lookup ? lookup(m_edit_id) : nullptr;
    if (!p) return;
    // The pixels: decoded, else the thumbnail, else the placeholder.
    auto raw = surface_for(p->path);
    if (!raw) if (auto* tc = ThumbCache::get(); tc && !p->path.empty()) raw = tc->ready(p->path);
    if (!raw) raw = dev::placeholder_surface(*p, 1600);
    // The preview: the edit without its crop (the box is drawn over it),
    // made again only when the edit (crop aside) or the pixels change.
    auto key = m_edit;
    key.crop_x = key.crop_y = 0;
    key.crop_w = key.crop_h = 1;
    if (!m_pre || m_pre_d != key || m_pre_src != raw.get()) {
        m_pre = dev::render(raw, key, 1600, false);
        m_pre_d = key;
        m_pre_src = raw.get();
    }
    // Fit it in the room left of the panel.
    // The panel: kPanel + its padding (2 x 16) + its margin (16).
    const double room_x = 24, room_y = 72, room_w = w - (kPanel + 48) - 48, room_h = h - room_y - 24;
    if (room_w <= 10 || room_h <= 10 || !m_pre) return;
    const double pw = m_pre->get_width(), ph = m_pre->get_height();
    const double k = std::min(room_w / pw, room_h / ph);
    m_ef = {room_x + (room_w - pw * k) / 2, room_y + (room_h - ph * k) / 2, pw * k, ph * k};
    cr->save();
    cr->translate(m_ef.x, m_ef.y);
    cr->scale(k, k);
    auto pat = Cairo::SurfacePattern::create(m_pre);
    pat->set_filter(Cairo::SurfacePattern::Filter::GOOD);
    cr->set_source(pat);
    cr->paint();
    cr->restore();

    // The crop box: the rest dimmed, a white frame, thirds, corners.
    const double cx = m_ef.x + m_edit.crop_x * m_ef.w, cy = m_ef.y + m_edit.crop_y * m_ef.h;
    const double cw = m_edit.crop_w * m_ef.w, ch = m_edit.crop_h * m_ef.h;
    cr->save();
    cr->set_fill_rule(Cairo::Context::FillRule::EVEN_ODD);
    cr->rectangle(m_ef.x, m_ef.y, m_ef.w, m_ef.h);
    cr->rectangle(cx, cy, cw, ch);
    cr->set_source_rgba(0, 0, 0, 0.6);
    cr->fill();
    cr->restore();
    if (m_edit.cropped() || m_crop_drag != CropDrag::None) {
        cr->set_source_rgba(1, 1, 1, 0.35);
        cr->set_line_width(1);
        for (int i = 1; i < 3; ++i) {
            cr->move_to(cx + cw * i / 3, cy); cr->line_to(cx + cw * i / 3, cy + ch);
            cr->move_to(cx, cy + ch * i / 3); cr->line_to(cx + cw, cy + ch * i / 3);
        }
        cr->stroke();
        cr->set_source_rgba(1, 1, 1, 0.95);
        cr->set_line_width(2);
        cr->rectangle(cx, cy, cw, ch);
        cr->stroke();
        cr->set_line_width(5);
        const double L = std::min({18.0, cw / 3, ch / 3});
        for (auto [x, y, sx, sy] : {std::tuple{cx, cy, 1, 1}, std::tuple{cx + cw, cy, -1, 1},
                                    std::tuple{cx, cy + ch, 1, -1}, std::tuple{cx + cw, cy + ch, -1, -1}}) {
            cr->move_to(x + sx * L, y);
            cr->line_to(x, y);
            cr->line_to(x, y + sy * L);
        }
        cr->stroke();
    }
    // While straightening: a level grid over the picture.
    if (m_edit.straighten != 0) {
        cr->set_source_rgba(1, 1, 1, 0.18);
        cr->set_line_width(1);
        for (int i = 1; i < 8; ++i) {
            cr->move_to(m_ef.x, m_ef.y + m_ef.h * i / 8);
            cr->line_to(m_ef.x + m_ef.w, m_ef.y + m_ef.h * i / 8);
        }
        cr->stroke();
    }
}

}  // namespace photos
