#pragma once
// model/Geo -- s015. Photos with a location, as pins on a map. GTK-free.
//
// The map (libshumate) draws tiles; this decides WHERE the pins go. Photos
// close together at the zoom shown become ONE pin with a count (clustering),
// so a trip of 300 photos is one pin far out and its streets close in. The
// distance is in screen pixels (Web Mercator, 256-px tiles), so the same
// rule holds at every zoom.
//
// A pin clicked becomes an Area -- the box around its photos -- which the
// grid's filter keeps (Filter::area). Like search, a VIEW: nothing written.

#include "model/Library.hpp"

#include <optional>
#include <string>
#include <vector>

namespace photos::model::geo {

struct Area {
    double south = 0, north = 0, west = 0, east = 0;   // degrees
    bool contains(double lat, double lon) const {
        return lat >= south && lat <= north && lon >= west && lon <= east;
    }
    bool operator==(const Area&) const = default;
};

struct Pin {
    double lat = 0, lon = 0;            // the middle of its photos
    std::vector<std::string> ids;       // newest first
    std::string place;                  // the place most of them share ("" = none)
    Area area;                          // the box around them (padded a little)
};

// Web Mercator: degrees -> world pixels at `zoom` (256 << zoom wide).
double world_x(double lon, double zoom);
double world_y(double lat, double zoom);

bool located(const Photo& p);   // has GPS, and not (0, 0) -- "no fix" in many cameras

// Pins for `photos` at `zoom`: any two photos within `radius_px` of a pin's
// first photo share it. Biggest pin first.
std::vector<Pin> cluster(const std::vector<const Photo*>& photos, double zoom, double radius_px = 44);

// The view that shows every photo: centre and zoom for a `w` x `h` map.
struct View { double lat = 20, lon = 0, zoom = 2; };
View fit(const std::vector<const Photo*>& photos, int w, int h, double max_zoom = 15);

// "63.42° N, 19.01° W"
std::string coords(double lat, double lon);
// What the filter line says: "Near Vik, Iceland" / "Near 63.42° N, 19.01° W".
std::string area_label(const Pin& pin);

}  // namespace photos::model::geo
