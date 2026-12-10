#pragma once
// Viewer -- s006. One photo, as big as the window: the full-size viewer and
// the slideshow.
//
// It covers the whole window (the Shell swaps it in for the body, so the
// sidebar goes too) and can go full screen (F11). The state -- which photo,
// fit or zoom, pan, playing -- is model::Viewer; this widget paints it and
// turns keys and the mouse into its verbs. Viewing is not an edit: nothing
// here touches the Library or the journal.
//
// Pixels: the file is decoded on a worker at full size (long side capped at
// kMaxSide), EXIF orientation applied, a few kept in memory (the current one
// and the neighbours, decoded ahead so the arrow keys feel instant). Until a
// photo arrives the grid's thumbnail stands in, blown up; a photo with no
// file (fixtures) or one that will not decode shows its placeholder.
//
// Chrome (top bar, side arrows, caption) fades out after a few seconds
// without the mouse moving, and comes back when it moves.

#include "widgets/Widgets.hpp"
#include "model/Library.hpp"
#include "model/Viewer.hpp"
#include "model/Develop.hpp"

#include <cairomm/surface.h>
#include <glibmm/dispatcher.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/revealer.h>
#include <gtkmm/scale.h>
#include <gtkmm/scrolledwindow.h>

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace photos {

class Viewer : public widgets::Overlay {
public:
    explicit Viewer(std::string_view name);
    ~Viewer() override;

    // Where the photos' details come from (the Shell's Library).
    std::function<const model::Photo*(const std::string&)> lookup;
    std::function<void()> on_close;          // Esc / the back button
    std::function<void(bool)> on_fullscreen; // F11 / the button: ask the window
    std::function<void(const std::string&)> on_current;  // the photo shown changed
    // s009: a plain key the viewer did not take (0-5, X): the Shell rates
    // the photo on screen. True = taken.
    std::function<bool(guint)> on_rate_key;
    std::function<void()> on_delete;   // s011: Delete -- the Shell asks first
    void refresh() { update_labels(); m_canvas.queue_draw(); }   // its photo's details changed

    // s016 -- editing, non-destructively. E (or the pencil) opens the editor
    // on the photo shown: rotate, flip, crop (drag on the photo), straighten,
    // exposure, contrast, saturation, warmth -- live, on a preview. Done hands
    // the whole edit to the Shell (ONE journal step); Cancel / Esc drops it.
    std::function<void(const std::string&, const model::develop::Develop&)> on_develop;
    std::function<void(const std::string&, int)> on_rotate;   // R / Shift+R outside the editor
    std::function<void(const std::string&)> on_save_copy;     // "Save as a new photo"
    std::function<void(const std::string&)> on_klimt;         // "Edit in Klimt"
    // s017 -- cull: with auto-advance on (A, or the button), a rating key
    // moves on to the next photo; the caption says how the walk stands.
    std::function<std::string(const std::vector<std::string>&)> describe_walk;
    void set_cull(bool on);
    void begin_edit();
    bool editing() const { return m_editing; }
    // The file changed on disk (Klimt saved it): decode it again.
    void forget(const std::string& path);

    // Open on `start` within `ids` (grid order). `play`: start the slideshow.
    void open(std::vector<std::string> ids, int start, bool play);
    void close();
    bool is_open() const { return m_open; }
    const std::string& current() const { return m_state.current(); }
    // The library was reloaded: drop photos that went, repaint.
    void library_changed(const std::vector<std::string>& ids_now);
    // A key, from the window's capture phase while the viewer is shown (the
    // viewer cannot count on holding the focus: a stack switch, a click on
    // the titlebar). True = taken.
    bool handle_key(guint keyval, Gdk::ModifierType state) { return on_key(keyval, state); }
    // The window went in or out of full screen (the button's icon follows).
    void set_fullscreen_shown(bool on);

    static constexpr int kMaxSide = 8192;
    static constexpr std::size_t kKeep = 4;   // decoded photos kept in memory

private:
    void build_chrome();
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    bool on_key(guint keyval, Gdk::ModifierType state);
    void changed(bool photo_changed);   // repaint + labels (+ decode ahead)
    void update_labels();
    void poke_chrome();                 // the mouse moved: show chrome, re-arm the hide
    void set_chrome(bool shown);
    void set_playing(bool on);
    void arm_slideshow();
    void step(bool forward);
    void start_fade();

    // ── pixels ──────────────────────────────────────────────────────────────
    Cairo::RefPtr<Cairo::ImageSurface> surface_for(const std::string& path);   // UI thread
    void want(const std::vector<std::string>& paths);   // queue decodes (first = most urgent)
    void work();
    void deliver();
    std::string path_of(const std::string& id) const;
    // s016: what the viewer shows for `id`: the decoded pixels with the
    // photo's edit applied (null until decoded).
    Cairo::RefPtr<Cairo::ImageSurface> shown(const std::string& id);

    // ── s016: the editor ────────────────────────────────────────────────────
    void build_editor();
    void end_edit(bool keep);
    void edit_changed();       // m_edit moved: repaint, values
    void sync_editor();        // the controls follow m_edit
    void draw_edit(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    void edit_rotate(int quarter_turns);
    void apply_aspect();
    double aspect_ratio() const;   // the chosen crop shape, w / h of the result (0 = free)
    model::develop::Size edit_picture() const;   // the turned picture's size (pixels, or the photo's)
    Gtk::Revealer   m_edit_reveal;
    Gtk::Box        m_edit_box{Gtk::Orientation::VERTICAL, 6};
    Gtk::ScrolledWindow m_edit_scroll;   // a short window scrolls the panel
    Gtk::DropDown   m_aspect;
    static constexpr int kSliders = 5;   // straighten, exposure, contrast, saturation, warmth
    Gtk::Scale      m_slider[kSliders];
    Gtk::Label      m_slider_value[kSliders];
    widgets::Button m_edit_button;
    widgets::Button m_cull_button;   // s017
    bool            m_cull = false;
    bool            m_editing = false;
    bool            m_syncing = false;
    std::string     m_edit_id;
    model::develop::Develop m_edit, m_edit_start;
    struct Frame { double x = 0, y = 0, w = 0, h = 0; } m_ef;   // the picture on screen while editing
    enum class CropDrag { None, Move, New } m_crop_drag = CropDrag::None;
    double          m_cd_x = 0, m_cd_y = 0;                     // where the crop drag began
    model::develop::Develop m_cd_start;
    Cairo::RefPtr<Cairo::ImageSurface> m_pre;                   // the editor's preview (uncropped)
    model::develop::Develop m_pre_d;
    const void*     m_pre_src = nullptr;
    static constexpr int kPanel = 320;   // the editor panel's width

    struct Result { std::string path; std::vector<unsigned char> argb; int w = 0, h = 0, stride = 0; bool ok = false; };
    std::mutex m_mu;
    std::condition_variable m_cv;
    std::deque<std::string> m_queue;     // front = most urgent
    std::deque<Result> m_done;
    bool m_stop = false;
    Glib::Dispatcher m_dispatch;
    std::jthread m_worker;
    // UI thread only:
    std::vector<std::pair<std::string, Cairo::RefPtr<Cairo::ImageSurface>>> m_mem;   // back = newest
    std::vector<std::string> m_failed;

    // ── widgets ─────────────────────────────────────────────────────────────
    Gtk::DrawingArea  m_canvas;
    widgets::Revealer m_top_reveal, m_bottom_reveal, m_prev_reveal, m_next_reveal;
    widgets::Box      m_top, m_bottom;
    widgets::Button   m_back, m_prev, m_next, m_zoom_out, m_zoom_fit, m_zoom_in, m_play, m_full;
    widgets::Label    m_title, m_position, m_zoom_label, m_caption, m_speed;

    model::Viewer m_state;
    bool m_open = false;
    bool m_chrome = true;
    bool m_full_shown = false;
    sigc::connection m_hide_timer, m_slide_timer, m_fade_tick;
    double m_last_mx = -1, m_last_my = -1;
    double m_drag_x = 0, m_drag_y = 0;
    // The slideshow's cross-fade: the photo before, fading out over kFadeMs.
    Cairo::RefPtr<Cairo::ImageSurface> m_fade_from;
    std::string m_fade_from_id;
    double m_fade = 1.0;   // 0 = all old, 1 = all new
    gint64 m_fade_start = 0;
    static constexpr int kFadeMs = 450;
    static constexpr int kHideMs = 2500;
};

}  // namespace photos
