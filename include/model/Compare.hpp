#pragma once
// model/Compare -- s017. Comparing photos side by side, and culling. GTK-free.
//
// COMPARE: two to four photos, each in its own pane, zoomed and panned
// TOGETHER -- the same spot of every photo at the same magnification, which
// is the only way to tell which of five near-identical shots is the sharp
// one. The shared view is a zoom relative to "fit" (1 = each photo fitted
// in its pane) and a centre in 0..1 of the picture; each pane works out its
// own pixels from that. One pane is ACTIVE (the keys rate it).
//
// CULL: going through many shots fast. A BURST is a run of photos (in the
// grid's order) from the same camera and folder taken within a minute of the
// one before -- Photos keeps dates to the minute, so that is the grain.
// Pick and reject are the s009 rating keys; the viewer's auto-advance moves
// on after each, and the compare view's "keep this one" rejects the rest.
//
// Viewing, not editing: nothing here writes. The ratings go through the
// metadata verbs like any rating.

#include "model/Library.hpp"

#include <string>
#include <vector>

namespace photos::model::compare {

inline constexpr int kMaxPanes = 4;

struct Rect { double x = 0, y = 0, w = 0, h = 0; };

// The panes for `n` photos in a `w` x `h` area, `gap` px apart: 2 side by
// side, 3 in a row, 4 in a 2 x 2 grid (a tall area stacks 2 and 3).
std::vector<Rect> layout(int n, double w, double h, double gap = 8);

class View {
public:
    double zoom() const { return m_zoom; }      // 1 = fit
    double cx() const { return m_cx; }          // the centre, 0..1 of the picture
    double cy() const { return m_cy; }
    bool fitted() const { return m_zoom <= 1.0; }
    void fit() { m_zoom = 1; m_cx = m_cy = 0.5; }
    // Zoom by `factor` keeping the picture point under (fx, fy) -- 0..1 of
    // the pane -- still.
    void zoom_by(double factor, double fx = 0.5, double fy = 0.5);
    // Drag: (dx, dy) screen px in a pane showing a picture `shown_w` x
    // `shown_h` px big (at the current zoom).
    void pan(double dx, double dy, double shown_w, double shown_h);
    // Where a `iw` x `ih` picture goes in `pane`: its top-left and scale.
    struct Place { double x = 0, y = 0, scale = 1; };
    Place place(const Rect& pane, double iw, double ih) const;
    std::string label() const;   // "Fit" / "300 %" (of fit)

    static constexpr double kMaxZoom = 32;
private:
    void clamp_centre();
    double m_zoom = 1, m_cx = 0.5, m_cy = 0.5;
};

}  // namespace photos::model::compare

namespace photos::model::cull {

// The bursts in `photos` (in that order): runs of 2+ photos, same folder and
// camera, each taken within `minutes` of the one before. Single shots are
// not bursts.
std::vector<std::vector<std::string>> bursts(const std::vector<const Photo*>& photos, int minutes = 1);
// The burst `id` is in (just {id} when it is in none).
std::vector<std::string> burst_of(const std::vector<const Photo*>& photos, const std::string& id, int minutes = 1);

// "3 picked · 2 rejected · 10 to go" over `ids` (picked = 1+ stars).
struct Tally { int picked = 0, rejected = 0, unrated = 0; };
Tally tally(const Library& lib, const std::vector<std::string>& ids);
std::string describe(const Tally& t);

// "YYYY-MM-DD HH:MM" -> minutes since 2000 (for the burst gap); -1 if not a date.
long long minutes_of(std::string_view taken);

}  // namespace photos::model::cull
