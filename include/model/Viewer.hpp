#pragma once
// model::Viewer -- s006. The full-size viewer's state, GTK-free.
//
// What the viewer shows is a WALK: the photos the grid was showing when it
// opened (in grid order) and where you are in it. Plus the view onto the
// current picture: "fit" (the whole photo, never blown up past 100 %) or a
// zoom scale with a pan offset, kept so the picture never drifts off screen.
// Plus the slideshow: playing or not, and how long each photo stays.
//
// Viewing is not an edit: nothing here goes through the journal, and nothing
// here touches the Library. The widget (src/Viewer.cpp) paints from it and
// feeds it the keys; the selftest drives it headless.

#include <string>
#include <vector>

namespace photos::model {

class Viewer {
public:
    // ── the walk ───────────────────────────────────────────────────────────
    // Open on `start` (its index in `ids`; clamped). Resets the view to fit.
    void open(std::vector<std::string> ids, int start);
    bool empty() const { return m_ids.empty(); }
    int  size()  const { return int(m_ids.size()); }
    int  index() const { return m_at; }
    const std::string& current() const;               // "" when empty
    const std::vector<std::string>& ids() const { return m_ids; }
    // The ones worth decoding ahead: next, then previous (no duplicates, not current).
    std::vector<std::string> neighbours() const;

    // Each returns true if the photo changed (and resets the view to fit).
    // next/prev stop at the ends; the slideshow's advance() wraps.
    bool next();
    bool prev();
    bool first();
    bool last();
    bool go(int index);
    bool advance();
    // "12 / 340"
    std::string position() const;

    // A photo left the walk (the library was rescanned): drop it, keep place.
    void keep_only(const std::vector<std::string>& still_there);

    // ── the view ───────────────────────────────────────────────────────────
    void set_image(int w, int h);            // the picture's pixels (0 = not known yet)
    void set_viewport(int w, int h);         // the area it is drawn in
    bool fitted() const { return m_fit; }
    double scale() const;                    // pixels on screen per image pixel
    double fit_scale() const;                // the scale "fit" uses (<= 1)
    // Where the image's top-left lands in the viewport, at scale().
    double origin_x() const;
    double origin_y() const;

    void fit();                              // back to the whole photo
    void actual_size();                      // 100 %, centred
    // One zoom step in / out, keeping the viewport point (px, py) still.
    // (px, py) < 0 = the centre. Zooming out past fit lands on fit.
    void zoom_in(double px = -1, double py = -1);
    void zoom_out(double px = -1, double py = -1);
    // Multiply the scale (a pinch / smooth scroll), same anchor rule.
    void zoom_by(double factor, double px = -1, double py = -1);
    // Drag: move the picture by (dx, dy) screen px, clamped to its edges.
    void pan(double dx, double dy);
    // "Fit" or "250 %"
    std::string zoom_label() const;

    static constexpr double kMinScale = 0.05;
    static constexpr double kMaxScale = 16.0;
    static const std::vector<double>& zoom_steps();

    // ── the slideshow ──────────────────────────────────────────────────────
    bool playing() const { return m_playing; }
    void set_playing(bool on) { m_playing = on; }
    int  seconds() const { return kSeconds[m_speed]; }
    void slower();                            // one step longer per photo
    void faster();                            // one step shorter
    static constexpr int kSeconds[] = {2, 3, 5, 8, 13};
    static constexpr int kDefaultSpeed = 2;   // 5 s

private:
    void reset_view() { m_fit = true; m_cx = m_cy = 0.5; }
    void set_scale(double s, double px, double py);
    void clamp_centre();

    std::vector<std::string> m_ids;
    int    m_at = 0;
    int    m_iw = 0, m_ih = 0, m_vw = 0, m_vh = 0;
    bool   m_fit = true;
    double m_scale = 1.0;
    double m_cx = 0.5, m_cy = 0.5;   // the image point (0..1) at the viewport centre
    bool   m_playing = false;
    int    m_speed = kDefaultSpeed;
};

}  // namespace photos::model
