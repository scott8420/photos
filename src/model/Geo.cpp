#include "model/Geo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

// model/Geo.cpp -- pins and clusters. See the header.

namespace photos::model::geo {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxLat = 85.05112878;   // Web Mercator's edge
}

double world_x(double lon, double zoom) {
    return (lon + 180.0) / 360.0 * 256.0 * std::pow(2.0, zoom);
}

double world_y(double lat, double zoom) {
    const double l = std::clamp(lat, -kMaxLat, kMaxLat) * kPi / 180.0;
    return (1.0 - std::log(std::tan(l) + 1.0 / std::cos(l)) / kPi) / 2.0 * 256.0 * std::pow(2.0, zoom);
}

bool located(const Photo& p) {
    return p.exif.has_gps && !(p.exif.lat == 0 && p.exif.lon == 0) &&
           std::abs(p.exif.lat) <= 90 && std::abs(p.exif.lon) <= 180;
}

std::vector<Pin> cluster(const std::vector<const Photo*>& photos, double zoom, double radius_px) {
    auto sorted = photos;
    std::stable_sort(sorted.begin(), sorted.end(), [](auto* a, auto* b) { return a->taken > b->taken; });
    struct Acc { double x, y; double sum_lat = 0, sum_lon = 0; Pin pin; std::map<std::string, int> places; };
    std::vector<Acc> acc;
    const double r2 = radius_px * radius_px;
    for (const auto* p : sorted) {
        if (!located(*p)) continue;
        const double x = world_x(p->exif.lon, zoom), y = world_y(p->exif.lat, zoom);
        Acc* hit = nullptr;
        for (auto& a : acc) {
            const double dx = a.x - x, dy = a.y - y;
            if (dx * dx + dy * dy <= r2) { hit = &a; break; }
        }
        if (!hit) {
            acc.push_back({x, y, 0, 0, {}, {}});
            hit = &acc.back();
            hit->pin.area = {p->exif.lat, p->exif.lat, p->exif.lon, p->exif.lon};
        }
        hit->sum_lat += p->exif.lat;
        hit->sum_lon += p->exif.lon;
        hit->pin.ids.push_back(p->id);
        if (!p->place.empty()) ++hit->places[p->place];
        auto& a = hit->pin.area;
        a.south = std::min(a.south, p->exif.lat);
        a.north = std::max(a.north, p->exif.lat);
        a.west  = std::min(a.west, p->exif.lon);
        a.east  = std::max(a.east, p->exif.lon);
    }
    std::vector<Pin> out;
    for (auto& a : acc) {
        const double n = double(a.pin.ids.size());
        a.pin.lat = a.sum_lat / n;
        a.pin.lon = a.sum_lon / n;
        // A place counts when it names at least half of the pin's photos.
        int best = 0;
        for (const auto& [place, c] : a.places)
            if (c > best) { best = c; a.pin.place = place; }
        if (best * 2 < int(a.pin.ids.size())) a.pin.place.clear();
        // Pad the box so a photo on its edge is surely inside (and a single
        // photo's box is not a point): ~100 m.
        a.pin.area.south -= 0.001; a.pin.area.north += 0.001;
        a.pin.area.west  -= 0.001; a.pin.area.east  += 0.001;
        out.push_back(std::move(a.pin));
    }
    std::stable_sort(out.begin(), out.end(), [](const Pin& a, const Pin& b) { return a.ids.size() > b.ids.size(); });
    return out;
}

View fit(const std::vector<const Photo*>& photos, int w, int h, double max_zoom) {
    double s = 90, n = -90, west = 180, e = -180;
    int count = 0;
    for (const auto* p : photos) {
        if (!located(*p)) continue;
        ++count;
        s = std::min(s, p->exif.lat); n = std::max(n, p->exif.lat);
        west = std::min(west, p->exif.lon); e = std::max(e, p->exif.lon);
    }
    View v;
    if (count == 0) return v;
    v.lat = (s + n) / 2;
    v.lon = (west + e) / 2;
    // The highest zoom at which the box (plus a margin) still fits.
    const double margin = 0.8;
    double z = max_zoom;
    for (; z > 1; z -= 0.25) {
        const double bw = world_x(e, z) - world_x(west, z);
        const double bh = world_y(s, z) - world_y(n, z);
        if (bw <= w * margin && bh <= h * margin) break;
    }
    v.zoom = std::max(1.0, z);
    return v;
}

std::string coords(double lat, double lon) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.2f° %c, %.2f° %c", std::abs(lat), lat < 0 ? 'S' : 'N',
                  std::abs(lon), lon < 0 ? 'W' : 'E');
    return buf;
}

std::string area_label(const Pin& pin) {
    return "Near " + (pin.place.empty() ? coords(pin.lat, pin.lon) : pin.place);
}

}  // namespace photos::model::geo
