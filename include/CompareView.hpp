#pragma once
// CompareView -- s017. Two to four photos side by side, zoomed and panned
// together (model::compare::View), for picking the best of a burst.
//
// Like the viewer it covers the whole window (the Shell's window stack) and
// takes its keys from the window's capture phase. One pane is ACTIVE (a
// bright frame): the rating keys rate it, K keeps it and rejects the others,
// Tab / arrows move on. Scroll zooms every pane about the same spot; drag
// pans them all. The pixels are decoded on a worker at up to kSide px.

#include "widgets/Widgets.hpp"
#include "model/Library.hpp"
#include "model/Compare.hpp"

#include <cairomm/surface.h>
#include <glibmm/dispatcher.h>
#include <gtkmm/drawingarea.h>

#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace photos {

class CompareView : public widgets::Overlay {
public:
    explicit CompareView(std::string_view name);
    ~CompareView() override;

    std::function<const model::Photo*(const std::string&)> lookup;
    std::function<void()> on_close;
    // A rating key on the active photo (0-5 / X). True = taken.
    std::function<bool(const std::string&, guint)> on_rate_key;
    // K: keep this one, reject the rest.
    std::function<void(const std::string&, const std::vector<std::string>&)> on_keep_only;

    void open(std::vector<std::string> ids);
    void close();
    bool is_open() const { return m_open; }
    bool handle_key(guint keyval, Gdk::ModifierType state);
    void refresh();   // ratings changed: captions
    const std::vector<std::string>& ids() const { return m_ids; }
    std::string active() const { return m_active < m_ids.size() ? m_ids[m_active] : std::string{}; }

    static constexpr int kSide = 3000;

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    std::vector<model::compare::Rect> panes(int w, int h) const;
    int pane_at(double x, double y) const;
    void set_active(std::size_t i);
    void update_labels();
    void decode(std::vector<std::pair<std::string, model::develop::Develop>> todo, unsigned generation);

    Gtk::DrawingArea m_canvas;
    widgets::Box     m_top;
    widgets::Button  m_back, m_keep, m_fit;
    widgets::Label   m_title, m_tally, m_zoom, m_hint;

    bool m_open = false;
    std::vector<std::string> m_ids;
    std::size_t m_active = 0;
    model::compare::View m_view;
    std::vector<Cairo::RefPtr<Cairo::ImageSurface>> m_pix;   // by pane (null until decoded)
    double m_drag_x = 0, m_drag_y = 0;
    double m_mx = -1, m_my = -1;

    std::mutex m_mu;
    std::vector<std::pair<std::size_t, Cairo::RefPtr<Cairo::ImageSurface>>> m_got;
    unsigned m_generation = 0;
    Glib::Dispatcher m_dispatch;
    std::jthread m_worker;
};

}  // namespace photos
