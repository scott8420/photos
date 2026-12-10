#pragma once
// Develop (UI side) -- s016. Runs a model::develop::Develop over pixels.
//
// Everything Photos draws is a Cairo ARGB32 surface (ThumbCache, the
// viewer), so the edit is applied there: the geometry with a Cairo
// transform (flip, turns, straighten + its zoom, crop), then the tone per
// pixel (model::develop::Tone). The original surface is never changed --
// a new one comes back. developed() keeps the results (by a key, the edit
// and the source) so a tile or the viewer pays once per edit, not per frame.

#include "model/Develop.hpp"
#include "model/Library.hpp"

#include <cairomm/surface.h>

#include <string>

namespace photos::dev {

using model::develop::Develop;

// The edit over `src`. `max_side` > 0 caps the result's long side (a
// preview); `crop` false shows the whole turned picture (the editor draws
// the crop box over it).
Cairo::RefPtr<Cairo::ImageSurface> render(const Cairo::RefPtr<Cairo::ImageSurface>& src, const Develop& d,
                                          int max_side = 0, bool crop = true);

// render(), remembered: the same key + edit + source surface returns the same
// result. The cache holds a few hundred small ones and a few big ones.
Cairo::RefPtr<Cairo::ImageSurface> developed(const std::string& key, const Cairo::RefPtr<Cairo::ImageSurface>& src,
                                             const Develop& d, int max_side = 0);

// A photo with no pixels (fixtures): its placeholder painted into a surface
// of its shape, so an edit shows on it too.
Cairo::RefPtr<Cairo::ImageSurface> placeholder_surface(const model::Photo& p, int long_side);

// Decode a file at full size (EXIF orientation applied) -> ARGB32. Null on failure.
// s017: `max_side` > 0 decodes smaller (the compare view's panes). Safe on a worker.
Cairo::RefPtr<Cairo::ImageSurface> load_full(const std::string& path, std::string* error = nullptr, int max_side = 0);
// Save as JPEG (quality 92) or PNG by the extension. False + `error` on failure.
bool save(const Cairo::RefPtr<Cairo::ImageSurface>& s, const std::string& path, std::string* error = nullptr,
          int jpeg_quality = 92);   // s020: the export's quality
// s020: a smooth downscale to w x h (a new surface; `s` when it is that size already).
Cairo::RefPtr<Cairo::ImageSurface> scaled(const Cairo::RefPtr<Cairo::ImageSurface>& s, int w, int h);

}  // namespace photos::dev
