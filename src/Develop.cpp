#include "Develop.hpp"
#include "Thumbnail.hpp"

#include <cairomm/context.h>
#include <gdkmm/pixbuf.h>

#include <algorithm>
#include <cmath>
#include <list>
#include <numbers>

// Develop.cpp -- the edit over Cairo surfaces. See the header.

namespace photos::dev {

namespace md = model::develop;

Cairo::RefPtr<Cairo::ImageSurface> render(const Cairo::RefPtr<Cairo::ImageSurface>& src, const Develop& d,
                                          int max_side, bool crop) {
    if (!src) return {};
    const double W = src->get_width(), H = src->get_height();
    if (W <= 0 || H <= 0) return src;
    const auto t = md::turned(W, H, d);
    const double cw = crop ? t.w * d.crop_w : t.w, ch = crop ? t.h * d.crop_h : t.h;
    double k = 1;
    if (max_side > 0) k = std::min(1.0, max_side / std::max(cw, ch));
    const int ow = std::max(1, int(std::lround(cw * k))), oh = std::max(1, int(std::lround(ch * k)));
    auto out = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, ow, oh);
    {
        auto cr = Cairo::Context::create(out);
        cr->scale(ow / cw, oh / ch);
        if (crop) cr->translate(-d.crop_x * t.w, -d.crop_y * t.h);
        cr->translate(t.w / 2, t.h / 2);
        if (d.straighten != 0) {
            cr->rotate(d.straighten * std::numbers::pi / 180.0);
            const double z = md::straighten_zoom(t.w, t.h, d.straighten);
            cr->scale(z, z);
        }
        cr->rotate(d.turns * std::numbers::pi / 2);
        if (d.flip) cr->scale(-1, 1);
        cr->translate(-W / 2, -H / 2);
        auto pat = Cairo::SurfacePattern::create(src);
        pat->set_filter(Cairo::SurfacePattern::Filter::GOOD);
        pat->set_extend(Cairo::Pattern::Extend::PAD);   // no see-through hairline at the edges
        cr->set_source(pat);
        cr->paint();
    }
    const auto tone = md::make_tone(d);
    if (!tone.identity) {
        out->flush();
        unsigned char* data = out->get_data();
        const int stride = out->get_stride();
        for (int y = 0; y < oh; ++y) {
            auto* px = data + std::size_t(y) * std::size_t(stride);
            for (int x = 0; x < ow; ++x, px += 4) {
                // ARGB32 in native order: B G R A on little-endian. Photos are
                // opaque, so premultiplied = straight here.
                std::uint8_t b = px[0], g = px[1], r = px[2];
                tone.apply(r, g, b);
                px[0] = b; px[1] = g; px[2] = r;
            }
        }
        out->mark_dirty();
    }
    return out;
}

namespace {
struct Entry {
    std::string key;
    Develop d;
    const void* src = nullptr;
    int max_side = 0;
    Cairo::RefPtr<Cairo::ImageSurface> keep_src;   // so `src` cannot be reused by another surface
    Cairo::RefPtr<Cairo::ImageSurface> out;
};
std::list<Entry>& cache() {
    static std::list<Entry> c;   // front = most recent
    return c;
}
}  // namespace

Cairo::RefPtr<Cairo::ImageSurface> developed(const std::string& key, const Cairo::RefPtr<Cairo::ImageSurface>& src,
                                             const Develop& d, int max_side) {
    if (!src || d.identity()) return src;
    auto& c = cache();
    for (auto it = c.begin(); it != c.end(); ++it) {
        if (it->key != key) continue;
        if (it->d == d && it->src == src.get() && it->max_side == max_side) {
            c.splice(c.begin(), c, it);
            return c.front().out;
        }
        c.erase(it);   // the same photo, another edit or source: replaced
        break;
    }
    c.push_front({key, d, src.get(), max_side, src, render(src, d, max_side)});
    // Small ones are cheap to keep; big ones (the viewer's) are not.
    std::size_t big = 0, n = 0;
    for (auto it = c.begin(); it != c.end();) {
        const bool is_big = it->out->get_width() * it->out->get_height() > 1'000'000;
        if ((is_big && ++big > 3) || ++n > 400) it = c.erase(it);
        else ++it;
    }
    return c.front().out;
}

Cairo::RefPtr<Cairo::ImageSurface> placeholder_surface(const model::Photo& p, int long_side) {
    // Kept, so developed() sees the same source each time and hits its cache.
    static std::list<std::pair<std::string, Cairo::RefPtr<Cairo::ImageSurface>>> made;
    const std::string key = p.id + "@" + std::to_string(long_side);
    for (auto it = made.begin(); it != made.end(); ++it)
        if (it->first == key) { made.splice(made.begin(), made, it); return made.front().second; }
    const double pw = p.width > 0 ? p.width : 3, ph = p.height > 0 ? p.height : 2;
    const double k = long_side / std::max(pw, ph);
    const int w = std::max(1, int(pw * k)), h = std::max(1, int(ph * k));
    auto s = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, w, h);
    auto cr = Cairo::Context::create(s);
    paint_placeholder(cr, p, 0, 0, w, h);
    made.emplace_front(key, s);
    if (made.size() > 200) made.pop_back();
    return s;
}

Cairo::RefPtr<Cairo::ImageSurface> load_full(const std::string& path, std::string* error, int max_side) {
    Glib::RefPtr<Gdk::Pixbuf> pb;
    try {
        pb = Gdk::Pixbuf::create_from_file(path);
        if (auto o = pb->apply_embedded_orientation()) pb = o;
        if (const int big = std::max(pb->get_width(), pb->get_height()); max_side > 0 && big > max_side) {
            const double k = double(max_side) / big;
            pb = pb->scale_simple(std::max(1, int(pb->get_width() * k + 0.5)),
                                  std::max(1, int(pb->get_height() * k + 0.5)), Gdk::InterpType::BILINEAR);
        }
    } catch (const Glib::Error& e) {
        if (error) *error = e.what();
        return {};
    }
    const int w = pb->get_width(), h = pb->get_height(), n = pb->get_n_channels(), rs = pb->get_rowstride();
    const bool alpha = pb->get_has_alpha();
    auto s = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, w, h);
    s->flush();
    unsigned char* d = s->get_data();
    const int ds = s->get_stride();
    const guint8* src = pb->get_pixels();
    for (int y = 0; y < h; ++y) {
        const guint8* sp = src + std::size_t(y) * std::size_t(rs);
        auto* dp = reinterpret_cast<std::uint32_t*>(d + std::size_t(y) * std::size_t(ds));
        for (int x = 0; x < w; ++x, sp += n) {
            const std::uint32_t a = alpha ? sp[3] : 255;
            dp[x] = (a << 24) | ((sp[0] * a / 255) << 16) | ((sp[1] * a / 255) << 8) | (sp[2] * a / 255);
        }
    }
    s->mark_dirty();
    return s;
}

Cairo::RefPtr<Cairo::ImageSurface> scaled(const Cairo::RefPtr<Cairo::ImageSurface>& s, int w, int h) {
    if (!s || (s->get_width() == w && s->get_height() == h) || w <= 0 || h <= 0) return s;
    // Halve with GOOD while more than 2x too big (Cairo's GOOD is a box filter
    // per step -- halving keeps it sharp without aliasing), then the rest.
    auto cur = s;
    while (cur->get_width() / 2 >= w && cur->get_height() / 2 >= h) {
        auto half = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, cur->get_width() / 2, cur->get_height() / 2);
        auto cr = Cairo::Context::create(half);
        cr->scale(0.5, 0.5);
        auto pat = Cairo::SurfacePattern::create(cur);
        pat->set_filter(Cairo::SurfacePattern::Filter::GOOD);
        cr->set_source(pat);
        cr->paint();
        cur = half;
    }
    auto out = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, w, h);
    auto cr = Cairo::Context::create(out);
    cr->scale(double(w) / cur->get_width(), double(h) / cur->get_height());
    auto pat = Cairo::SurfacePattern::create(cur);
    pat->set_filter(Cairo::SurfacePattern::Filter::BEST);
    pat->set_extend(Cairo::Pattern::Extend::PAD);
    cr->set_source(pat);
    cr->paint();
    return out;
}

bool save(const Cairo::RefPtr<Cairo::ImageSurface>& s, const std::string& path, std::string* error, int jpeg_quality) {
    if (!s) { if (error) *error = "nothing to save"; return false; }
    s->flush();
    const int w = s->get_width(), h = s->get_height(), ss = s->get_stride();
    auto pb = Gdk::Pixbuf::create(Gdk::Colorspace::RGB, false, 8, w, h);
    const int rs = pb->get_rowstride();
    guint8* dst = pb->get_pixels();
    const unsigned char* src = s->get_data();
    for (int y = 0; y < h; ++y) {
        const auto* sp = reinterpret_cast<const std::uint32_t*>(src + std::size_t(y) * std::size_t(ss));
        guint8* dp = dst + std::size_t(y) * std::size_t(rs);
        for (int x = 0; x < w; ++x, dp += 3) {
            const std::uint32_t v = sp[x];
            dp[0] = guint8(v >> 16); dp[1] = guint8(v >> 8); dp[2] = guint8(v);
        }
    }
    std::string lower = path;
    for (auto& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    const bool png = lower.ends_with(".png");
    try {
        if (png) pb->save(path, "png");
        else pb->save(path, "jpeg", std::vector<Glib::ustring>{"quality"}, std::vector<Glib::ustring>{std::to_string(std::clamp(jpeg_quality, 10, 100))});
    } catch (const Glib::Error& e) {
        if (error) *error = e.what();
        return false;
    }
    return true;
}

}  // namespace photos::dev
