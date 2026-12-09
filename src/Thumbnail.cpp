#include "Thumbnail.hpp"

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

}  // namespace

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

void Thumbnail::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    rounded(cr, 0, 0, w, h, std::min(w, h) * 0.08);
    cr->clip();
    paint(cr, m_photo, 0, 0, w, h);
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
    if (n == 1) { paint(cr, m_photos[0], 0, 0, w, h); return; }
    if (n == 2) {
        const double hw = (w - gap) / 2;
        paint(cr, m_photos[0], 0, 0, hw, h);
        paint(cr, m_photos[1], hw + gap, 0, hw, h);
        return;
    }
    // 3 or 4: the newest takes the left half, the rest stack on the right.
    const double hw = (w - gap) / 2;
    paint(cr, m_photos[0], 0, 0, hw, h);
    const std::size_t rest = n - 1;
    const double rh = (h - gap * (rest - 1)) / rest;
    for (std::size_t i = 0; i < rest; ++i)
        paint(cr, m_photos[i + 1], hw + gap, i * (rh + gap), hw, rh);
}

}  // namespace photos
