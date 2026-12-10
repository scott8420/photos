#pragma once
// Thumbnail / FolderCover -- s001. The two pictures Photos draws.
//
// Both paint a photo's placeholder (model::Photo::top / bottom, a two-stop
// gradient with a faint sun-and-hills mark so a grid of them reads as photos).
// That is all fixtures have. When the real source lands, Thumbnail grows a
// texture that replaces the placeholder once loaded; the page that holds it
// does not change. Square tiles, cropped, like every photo grid.
//
// Per-tile widgets: named for the Inspector, NOT registered (there are
// hundreds; the registry is for surfaces -- widgets::unregistered).

#include "model/Library.hpp"

#include <gtkmm/drawingarea.h>
#include <cairomm/context.h>

#include <vector>

namespace photos {

class Thumbnail : public Gtk::DrawingArea {
public:
    Thumbnail(const model::Photo& photo, int size);
    void set_size(int size);
    void set_frame(int w, int h);   // s002: not square (the info drawer's preview)
    const std::string& id() const { return m_photo.id; }
    // s009: the rating badge follows edits (the tile keeps a copy of the photo).
    void set_rating(int rating);
    void set_develop(const model::develop::Develop& d);   // s016: the edit follows too
    void set_badges(bool on) { m_badges = on; }   // the drawer's preview: none

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    model::Photo m_photo;
    bool m_badges = true;   // s009
};

// s006: the placeholder alone (gradient, sun, hills) -- what the viewer
// shows for a photo with no pixels (fixtures, or a file that will not decode).
void paint_placeholder(const Cairo::RefPtr<Cairo::Context>& cr, const model::Photo& p,
                       double x, double y, double w, double h);

class FolderCover : public Gtk::DrawingArea {
public:
    // Up to four photos, newest first: one fills it, two split it, 3-4 a mosaic.
    FolderCover(std::vector<model::Photo> photos, int size);

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    std::vector<model::Photo> m_photos;
};

}  // namespace photos
