#pragma once
// MapPage -- s015. Every photo with a location, as pins on a map.
//
// With libshumate (PHOTOS_HAVE_SHUMATE, see CMakeLists.txt) the page is an
// OpenStreetMap map: photos close together share one pin -- the newest one's
// thumbnail and a count -- and the pins regroup as you zoom (model::geo::
// cluster). Without libshumate the same pins are listed as place cards.
// Either way a click on a pin shows All photos for that spot (the filter's
// area: "Near Vik, Iceland"), cleared with the filter's x like the rest.
//
// The model decides where pins go; the page only draws them.

#include "widgets/Widgets.hpp"
#include "model/Library.hpp"
#include "model/Geo.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace photos {

class MapPage : public widgets::Box {
public:
    explicit MapPage(std::string_view name);
    ~MapPage() override;

    void show(const model::Library& lib);
    // "Show on map": close in on one spot (the next show() keeps the view).
    void center_on(double lat, double lon);
    static bool has_tiles();   // built with libshumate

    std::function<void(const model::geo::Pin&)> on_open;

private:
    widgets::Box            m_header;
    widgets::Label          m_title;
    widgets::Label          m_sub;
    const model::Library*   m_lib = nullptr;
    std::vector<const model::Photo*> m_located;
    void rebuild_pins();
    Gtk::Widget* make_pin(const model::geo::Pin& pin, int size);

#ifdef PHOTOS_HAVE_SHUMATE
    // The libshumate objects stay in MapPage.cpp: its 1.2 headers name a
    // parameter `this`, which only C can read, so only that file includes them.
    struct Tiles;
    std::unique_ptr<Tiles>    m_tiles;
    int                       m_pin_zoom = -1;     // the whole zoom the pins were made for
    bool                      m_fitted = false;    // the first view was set
    bool                      m_rebuild_queued = false;
public:
    void zoom_changed();
private:
#else
    widgets::ScrolledWindow   m_scroll;
    widgets::FlowBox          m_cards;
#endif
};

}  // namespace photos
