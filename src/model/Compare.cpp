#include "model/Compare.hpp"
#include "model/Metadata.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

// model/Compare.cpp -- side by side, bursts, the cull tally. See the header.

namespace photos::model::compare {

std::vector<Rect> layout(int n, double w, double h, double gap) {
    n = std::clamp(n, 1, kMaxPanes);
    int cols = n, rows = 1;
    if (n == 4) { cols = 2; rows = 2; }
    else if (h > w * 1.15) { cols = 1; rows = n; }   // a tall area: stacked
    const double pw = (w - gap * (cols - 1)) / cols, ph = (h - gap * (rows - 1)) / rows;
    std::vector<Rect> out;
    for (int i = 0; i < n; ++i) {
        const int c = i % cols, r = i / cols;
        out.push_back({c * (pw + gap), r * (ph + gap), pw, ph});
    }
    return out;
}

void View::clamp_centre() {
    // At zoom z the pane sees 1/z of the picture: keep that window inside it.
    const double half = 0.5 / m_zoom;
    m_cx = m_zoom <= 1 ? 0.5 : std::clamp(m_cx, half, 1 - half);
    m_cy = m_zoom <= 1 ? 0.5 : std::clamp(m_cy, half, 1 - half);
}

void View::zoom_by(double factor, double fx, double fy) {
    const double before = m_zoom;
    m_zoom = std::clamp(m_zoom * factor, 1.0, kMaxZoom);
    if (m_zoom == before) return;
    // The picture point under (fx, fy) stays: p = c + (f - 0.5) / zoom.
    const double px = m_cx + (fx - 0.5) / before, py = m_cy + (fy - 0.5) / before;
    m_cx = px - (fx - 0.5) / m_zoom;
    m_cy = py - (fy - 0.5) / m_zoom;
    clamp_centre();
}

void View::pan(double dx, double dy, double shown_w, double shown_h) {
    if (m_zoom <= 1 || shown_w <= 0 || shown_h <= 0) return;
    m_cx -= dx / shown_w;
    m_cy -= dy / shown_h;
    clamp_centre();
}

View::Place View::place(const Rect& pane, double iw, double ih) const {
    Place p;
    if (iw <= 0 || ih <= 0) return p;
    const double fit = std::min(pane.w / iw, pane.h / ih);
    p.scale = fit * m_zoom;
    const double sw = iw * p.scale, sh = ih * p.scale;
    if (m_zoom <= 1) {
        p.x = pane.x + (pane.w - sw) / 2;
        p.y = pane.y + (pane.h - sh) / 2;
    } else {
        // The centre point of the picture at the pane's centre -- unless the
        // picture is narrower than the pane that way, then centred.
        p.x = sw <= pane.w ? pane.x + (pane.w - sw) / 2 : pane.x + pane.w / 2 - m_cx * sw;
        p.y = sh <= pane.h ? pane.y + (pane.h - sh) / 2 : pane.y + pane.h / 2 - m_cy * sh;
    }
    return p;
}

std::string View::label() const {
    if (m_zoom <= 1) return "Fit";
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d %%", int(std::lround(m_zoom * 100)));
    return buf;
}

}  // namespace photos::model::compare

namespace photos::model::cull {

long long minutes_of(std::string_view t) {
    if (t.size() < 16) return -1;
    auto n = [&](std::size_t at, std::size_t len) {
        long long v = 0;
        for (std::size_t i = at; i < at + len; ++i) {
            if (t[i] < '0' || t[i] > '9') return -1LL;
            v = v * 10 + (t[i] - '0');
        }
        return v;
    };
    const long long y = n(0, 4), mo = n(5, 2), d = n(8, 2), h = n(11, 2), mi = n(14, 2);
    if (y < 0 || mo < 1 || mo > 12 || d < 1 || h < 0 || mi < 0) return -1;
    // Days from a civil date (Howard Hinnant's algorithm), then minutes.
    const long long yy = y - (mo <= 2);
    const long long era = (yy >= 0 ? yy : yy - 399) / 400;
    const long long yoe = yy - era * 400;
    const long long doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long long days = era * 146097 + doe - 719468 - 10957;   // since 2000-01-01
    return (days * 24 + h) * 60 + mi;
}

std::vector<std::vector<std::string>> bursts(const std::vector<const Photo*>& photos, int minutes) {
    std::vector<std::vector<std::string>> out;
    std::vector<std::string> run;
    const Photo* last = nullptr;
    auto flush = [&] {
        if (run.size() >= 2) out.push_back(run);
        run.clear();
    };
    for (const auto* p : photos) {
        const long long m = minutes_of(p->taken);
        bool joins = false;
        if (last && m >= 0) {
            const long long lm = minutes_of(last->taken);
            joins = lm >= 0 && std::llabs(m - lm) <= minutes && p->folder == last->folder &&
                    p->exif.camera == last->exif.camera;
        }
        if (!joins) flush();
        run.push_back(p->id);
        last = p;
    }
    flush();
    return out;
}

std::vector<std::string> burst_of(const std::vector<const Photo*>& photos, const std::string& id, int minutes) {
    for (auto& b : bursts(photos, minutes))
        if (std::find(b.begin(), b.end(), id) != b.end()) return b;
    return {id};
}

Tally tally(const Library& lib, const std::vector<std::string>& ids) {
    Tally t;
    for (const auto& id : ids) {
        const auto* p = lib.find(id);
        if (!p) continue;
        if (p->rating == meta::kRejected) ++t.rejected;
        else if (p->rating > 0) ++t.picked;
        else ++t.unrated;
    }
    return t;
}

std::string describe(const Tally& t) {
    return std::to_string(t.picked) + " picked  ·  " + std::to_string(t.rejected) + " rejected  ·  " +
           std::to_string(t.unrated) + " to go";
}

}  // namespace photos::model::cull
