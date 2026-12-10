#include "Thumbnail.hpp"
#include "ThumbCache.hpp"
#include "model/Filter.hpp"
#include "Develop.hpp"

#include <algorithm>

#include <cmath>
#include <numbers>

// Thumbnail.cpp -- painting the placeholder. Cairo only; no files read.

namespace photos {

namespace {

void rounded(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double w, double h, double r) {
    const double pi = std::numbers::pi;
    cr->begin_new_sub_path();
    cr->arc(x + w - r, y + r, r, -pi / 2, 0);
    cr->arc(x + w - r, y + h - r, r, 0, pi / 2);
    cr->arc(x + r, y + h - r, r, pi / 2, pi);
    cr->arc(x + r, y + r, r, pi, 3 * pi / 2);
    cr->close_path();
}

// The placeholder: gradient, a sun, two hills. Proportional, so it reads at
// 96 px and at 248.
void paint(const Cairo::RefPtr<Cairo::Context>& cr, const model::Photo& p,
           double x, double y, double w, double h) {
    auto g = Cairo::LinearGradient::create(x, y, x + w * 0.3, y + h);
    g->add_color_stop_rgb(0, p.top.r / 255.0, p.top.g / 255.0, p.top.b / 255.0);
    g->add_color_stop_rgb(1, p.bottom.r / 255.0, p.bottom.g / 255.0, p.bottom.b / 255.0);
    cr->save();
    cr->rectangle(x, y, w, h);
    cr->clip();
    cr->set_source(g);
    cr->paint();

    // Where the sun sits varies by id, so a folder is not 9 identical tiles.
    unsigned seed = 0;
    for (char c : p.id) seed = seed * 31 + static_cast<unsigned char>(c);
    const double sx = x + w * (0.25 + (seed % 50) / 100.0);
    const double sy = y + h * (0.22 + (seed % 7) / 50.0);
    cr->set_source_rgba(1, 1, 1, 0.55);
    cr->arc(sx, sy, std::min(w, h) * 0.09, 0, 2 * std::numbers::pi);
    cr->fill();

    cr->set_source_rgba(0, 0, 0, 0.22);
    cr->move_to(x, y + h);
    cr->line_to(x, y + h * 0.72);
    cr->line_to(x + w * 0.38, y + h * (0.48 + (seed % 5) / 40.0));
    cr->line_to(x + w * 0.70, y + h * 0.78);
    cr->line_to(x + w, y + h * 0.62);
    cr->line_to(x + w, y + h);
    cr->close_path();
    cr->fill();
    cr->set_source_rgba(0, 0, 0, 0.18);
    cr->move_to(x, y + h);
    cr->line_to(x, y + h * 0.86);
    cr->line_to(x + w * 0.55, y + h * 0.70);
    cr->line_to(x + w, y + h * 0.88);
    cr->line_to(x + w, y + h);
    cr->close_path();
    cr->fill();
    cr->restore();
}

// s003: the real pixels when the cache has them, cropped to fill (like every
// photo grid); else the placeholder, and ask for them. Asking from draw means
// only tiles that are actually painted (on screen) queue a decode. `owner`
// redraws when they arrive; a dead owner's slot drops out (sigc::trackable).
void paint_photo(const Cairo::RefPtr<Cairo::Context>& cr, const model::Photo& p,
                 double x, double y, double w, double h, Gtk::Widget& owner) {
    auto* cache = ThumbCache::get();
    Cairo::RefPtr<Cairo::ImageSurface> s;
    if (cache && !p.path.empty()) {
        s = cache->ready(p.path);
        if (!s && !cache->failed(p.path))
            cache->request(p.path, sigc::mem_fun(owner, &Gtk::Widget::queue_draw));
    }
    // s016: the photo's edit, on the small pixels (or on its placeholder).
    if (!p.develop.identity()) {
        if (s) s = dev::developed(p.path + "#thumb", s, p.develop);
        else s = dev::developed("#ph:" + p.id, dev::placeholder_surface(p, 256), p.develop);
    }
    if (!s) { paint(cr, p, x, y, w, h); return; }
    const double sw = s->get_width(), sh = s->get_height();
    const double k = std::max(w / sw, h / sh);
    cr->save();
    cr->rectangle(x, y, w, h);
    cr->clip();
    cr->translate(x + (w - sw * k) / 2, y + (h - sh * k) / 2);
    cr->scale(k, k);
    auto pat = Cairo::SurfacePattern::create(s);
    pat->set_filter(Cairo::SurfacePattern::Filter::GOOD);
    cr->set_source(pat);
    cr->paint();
    cr->restore();
}

}  // namespace

void paint_placeholder(const Cairo::RefPtr<Cairo::Context>& cr, const model::Photo& p,
                       double x, double y, double w, double h) {
    paint(cr, p, x, y, w, h);
}

Thumbnail::Thumbnail(const model::Photo& photo, int size) : m_photo(photo) {
    set_name("thumb." + photo.id);
    add_css_class("thumb");
    set_size(size);
    set_draw_func(sigc::mem_fun(*this, &Thumbnail::draw));
    set_tooltip_text(photo.name);
}

void Thumbnail::set_size(int size) {
    set_content_width(size);
    set_content_height(size);
}

void Thumbnail::set_frame(int w, int h) {
    set_content_width(w);
    set_content_height(h);
}

void Thumbnail::set_rating(int rating) {
    if (m_photo.rating == rating) return;
    m_photo.rating = rating;
    queue_draw();
}

void Thumbnail::set_develop(const model::develop::Develop& d) {
    if (m_photo.develop == d) return;
    m_photo.develop = d;
    queue_draw();
}

void Thumbnail::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    rounded(cr, 0, 0, w, h, std::min(w, h) * 0.08);
    cr->clip();
    paint_photo(cr, m_photo, 0, 0, w, h, *this);
    if (!m_badges || m_photo.rating == 0) return;

    // s009: the rating, as a pill in the bottom-left corner. A reject dims
    // the photo and wears a red x instead -- still there, clearly set aside.
    const bool rejected = m_photo.rating < 0;
    if (rejected) {
        cr->set_source_rgba(0.05, 0.03, 0.08, 0.55);
        cr->paint();
    }
    auto layout = create_pango_layout(model::stars_text(m_photo.rating));
    Pango::FontDescription font;
    font.set_weight(Pango::Weight::BOLD);
    font.set_size(int(std::clamp(h * 0.075, 8.0, 13.0) * PANGO_SCALE));
    layout->set_font_description(font);
    int tw = 0, th = 0;
    layout->get_pixel_size(tw, th);
    const double pad = std::max(3.0, h * 0.025);
    const double bw = tw + pad * 2.4, bh = th + pad * 0.8;
    const double bx = rejected ? w - bw - pad * 1.5 : pad * 1.5;
    const double by = rejected ? pad * 1.5 : h - bh - pad * 1.5;
    rounded(cr, bx, by, bw, bh, bh / 2);
    if (rejected) cr->set_source_rgba(0.86, 0.15, 0.27, 0.92);
    else          cr->set_source_rgba(0.08, 0.05, 0.14, 0.72);
    cr->fill();
    if (rejected) cr->set_source_rgb(1, 1, 1);
    else          cr->set_source_rgb(0.984, 0.749, 0.141);   // the drawer's star gold
    cr->move_to(bx + pad * 1.2, by + pad * 0.4);
    layout->show_in_cairo_context(cr);
}

FolderCover::FolderCover(std::vector<model::Photo> photos, int size) : m_photos(std::move(photos)) {
    add_css_class("thumb");
    set_content_width(size);
    set_content_height(size * 3 / 4);
    set_draw_func(sigc::mem_fun(*this, &FolderCover::draw));
}

void FolderCover::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    rounded(cr, 0, 0, w, h, 12);
    cr->clip();
    cr->set_source_rgba(1, 1, 1, 0.06);
    cr->paint();
    const double gap = 3;
    const auto n = m_photos.size();
    if (n == 0) return;
    if (n == 1) { paint_photo(cr, m_photos[0], 0, 0, w, h, *this); return; }
    if (n == 2) {
        const double hw = (w - gap) / 2;
        paint_photo(cr, m_photos[0], 0, 0, hw, h, *this);
        paint_photo(cr, m_photos[1], hw + gap, 0, hw, h, *this);
        return;
    }
    // 3 or 4: the newest takes the left half, the rest stack on the right.
    const double hw = (w - gap) / 2;
    paint_photo(cr, m_photos[0], 0, 0, hw, h, *this);
    const std::size_t rest = n - 1;
    const double rh = (h - gap * (rest - 1)) / rest;
    for (std::size_t i = 0; i < rest; ++i)
        paint_photo(cr, m_photos[i + 1], hw + gap, i * (rh + gap), hw, rh, *this);
}

}  // namespace photos
