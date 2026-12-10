#include "model/Viewer.hpp"

#include <algorithm>
#include <cmath>

// model/Viewer.cpp -- the viewer's walk, view and slideshow. See the header.

namespace photos::model {

namespace {
const std::string kNone;
}

const std::vector<double>& Viewer::zoom_steps() {
    static const std::vector<double> s = {0.05, 0.1, 0.17, 0.25, 0.33, 0.5, 0.67, 1.0,
                                          1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0};
    return s;
}

// ── the walk ────────────────────────────────────────────────────────────────

void Viewer::open(std::vector<std::string> ids, int start) {
    m_ids = std::move(ids);
    m_at = m_ids.empty() ? 0 : std::clamp(start, 0, int(m_ids.size()) - 1);
    m_iw = m_ih = 0;
    reset_view();
}

const std::string& Viewer::current() const {
    return m_ids.empty() ? kNone : m_ids[std::size_t(m_at)];
}

std::vector<std::string> Viewer::neighbours() const {
    std::vector<std::string> out;
    if (m_ids.size() < 2) return out;
    const int n = int(m_ids.size());
    for (int d : {1, -1, 2}) {
        const int i = ((m_at + d) % n + n) % n;
        const auto& id = m_ids[std::size_t(i)];
        if (i != m_at && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    }
    return out;
}

bool Viewer::go(int index) {
    if (m_ids.empty()) return false;
    index = std::clamp(index, 0, int(m_ids.size()) - 1);
    if (index == m_at) return false;
    m_at = index;
    m_iw = m_ih = 0;
    reset_view();
    return true;
}

bool Viewer::next()  { return go(m_at + 1); }
bool Viewer::prev()  { return go(m_at - 1); }
bool Viewer::first() { return go(0); }
bool Viewer::last()  { return go(int(m_ids.size()) - 1); }

bool Viewer::advance() {
    if (m_ids.size() < 2) return false;
    return m_at + 1 < int(m_ids.size()) ? go(m_at + 1) : go(0);
}

std::string Viewer::position() const {
    if (m_ids.empty()) return "0 / 0";
    return std::to_string(m_at + 1) + " / " + std::to_string(m_ids.size());
}

void Viewer::keep_only(const std::vector<std::string>& still_there) {
    if (m_ids.empty()) return;
    const std::string cur = current();
    std::vector<std::string> kept;
    int new_at = -1, before = 0;
    for (int i = 0; i < int(m_ids.size()); ++i) {
        const auto& id = m_ids[std::size_t(i)];
        const bool keep = std::find(still_there.begin(), still_there.end(), id) != still_there.end();
        if (!keep) continue;
        if (id == cur) new_at = int(kept.size());
        if (i < m_at) ++before;
        kept.push_back(id);
    }
    m_ids = std::move(kept);
    if (m_ids.empty()) { m_at = 0; return; }
    if (new_at >= 0) { m_at = new_at; return; }
    // The current one went: the one that followed it takes its place.
    m_at = std::min(before, int(m_ids.size()) - 1);
    m_iw = m_ih = 0;
    reset_view();
}

// ── the view ────────────────────────────────────────────────────────────────

void Viewer::set_image(int w, int h) {
    m_iw = std::max(0, w);
    m_ih = std::max(0, h);
    clamp_centre();
}

void Viewer::set_viewport(int w, int h) {
    m_vw = std::max(0, w);
    m_vh = std::max(0, h);
    clamp_centre();
}

double Viewer::fit_scale() const {
    if (m_iw <= 0 || m_ih <= 0 || m_vw <= 0 || m_vh <= 0) return 1.0;
    return std::min({1.0, double(m_vw) / m_iw, double(m_vh) / m_ih});
}

double Viewer::scale() const { return m_fit ? fit_scale() : m_scale; }

double Viewer::origin_x() const { return m_vw / 2.0 - m_cx * m_iw * scale(); }
double Viewer::origin_y() const { return m_vh / 2.0 - m_cy * m_ih * scale(); }

void Viewer::clamp_centre() {
    auto one = [](double c, int img, int view, double s) {
        const double shown = img * s;
        if (shown <= view || img <= 0) return 0.5;           // smaller than the view: centred
        const double half = (view / 2.0) / shown;
        return std::clamp(c, half, 1.0 - half);
    };
    const double s = scale();
    m_cx = one(m_cx, m_iw, m_vw, s);
    m_cy = one(m_cy, m_ih, m_vh, s);
}

void Viewer::fit() { reset_view(); }

void Viewer::actual_size() {
    m_fit = false;
    m_scale = 1.0;
    m_cx = m_cy = 0.5;
    clamp_centre();
}

void Viewer::set_scale(double s, double px, double py) {
    if (m_iw <= 0 || m_ih <= 0) return;
    if (px < 0 || py < 0) { px = m_vw / 2.0; py = m_vh / 2.0; }
    const double old = scale();
    // The image point under the anchor, before.
    const double ix = (px - origin_x()) / (m_iw * old);
    const double iy = (py - origin_y()) / (m_ih * old);
    s = std::clamp(s, kMinScale, kMaxScale);
    const double fs = fit_scale();
    if (s <= fs + 1e-9) { reset_view(); return; }            // at or below fit: fit
    m_fit = false;
    m_scale = s;
    // Keep that point under the anchor, after.
    const double ox = px - ix * m_iw * s;
    const double oy = py - iy * m_ih * s;
    m_cx = (m_vw / 2.0 - ox) / (m_iw * s);
    m_cy = (m_vh / 2.0 - oy) / (m_ih * s);
    clamp_centre();
}

void Viewer::zoom_in(double px, double py) {
    const double s = scale();
    for (double z : zoom_steps())
        if (z > s * 1.001) { set_scale(z, px, py); return; }
}

void Viewer::zoom_out(double px, double py) {
    const double s = scale();
    const auto& st = zoom_steps();
    for (auto it = st.rbegin(); it != st.rend(); ++it)
        if (*it < s * 0.999) { set_scale(*it, px, py); return; }
    reset_view();
}

void Viewer::zoom_by(double factor, double px, double py) {
    if (factor <= 0) return;
    set_scale(scale() * factor, px, py);
}

void Viewer::pan(double dx, double dy) {
    if (m_fit || m_iw <= 0 || m_ih <= 0) return;
    m_cx -= dx / (m_iw * m_scale);
    m_cy -= dy / (m_ih * m_scale);
    clamp_centre();
}

std::string Viewer::zoom_label() const {
    if (m_fit) return "Fit";
    return std::to_string(int(std::lround(m_scale * 100))) + " %";
}

// ── the slideshow ───────────────────────────────────────────────────────────

void Viewer::slower() { m_speed = std::min(m_speed + 1, int(std::size(kSeconds)) - 1); }
void Viewer::faster() { m_speed = std::max(m_speed - 1, 0); }

}  // namespace photos::model
