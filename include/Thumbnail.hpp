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
    const std::string& id() const { return m_photo.id; }

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    model::Photo m_photo;
};

class FolderCover : public Gtk::DrawingArea {
public:
    // Up to four photos, newest first: one fills it, two split it, 3-4 a mosaic.
    FolderCover(std::vector<model::Photo> photos, int size);

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    std::vector<model::Photo> m_photos;
};

}  // namespace photos
