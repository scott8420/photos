#pragma once
// model/Develop -- s016. Editing a photo WITHOUT touching it: the edit is a
// handful of numbers (turns, flip, crop, straighten, exposure, contrast,
// saturation, warmth) kept with the photo's other metadata -- in its .xmp
// sidecar (photos:Develop) and in metadata.json -- and applied every time
// the photo is drawn. The original file never changes; Reset brings it back.
// GTK-free: the numbers, their text form, the geometry and the tone curve.
// The UI (src/Develop.cpp) runs them over Cairo surfaces.
//
// Order, as the eye reads it: flip (mirror left-right), then quarter turns
// clockwise, then straighten (a small rotation, zoomed in just enough that
// no corner shows empty), then the crop -- a box in THAT picture, in 0..1 of
// its width and height -- then the tone, pixel by pixel.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace photos::model::develop {

struct Develop {
    int    turns = 0;          // quarter turns clockwise, 0..3
    bool   flip = false;       // mirrored left-right (before the turns)
    double crop_x = 0, crop_y = 0, crop_w = 1, crop_h = 1;   // in the turned + straightened picture, 0..1
    double straighten = 0;     // degrees, -20..20 (clockwise positive)
    int    exposure = 0;       // -100..100 (= -2..+2 EV)
    int    contrast = 0;       // -100..100
    int    saturation = 0;     // -100..100 (-100 = black and white)
    int    warmth = 0;         // -100..100 (blue .. amber)

    bool identity() const { return *this == Develop{}; }
    bool cropped() const { return crop_x > 0 || crop_y > 0 || crop_w < 1 || crop_h < 1; }
    bool toned() const { return exposure || contrast || saturation || warmth; }
    bool operator==(const Develop&) const = default;
};

inline constexpr double kMaxStraighten = 20;
inline constexpr double kMinCrop = 0.05;    // a crop is never thinner than 5 %

// Clamp every field into range (and the crop inside the picture).
Develop clamped(Develop d);

// "turns=1 flip=0 crop=0.1,0.1,0.8,0.8 straighten=2.5 exposure=10 ..." --
// only the fields that are not the default; "" for no edit. Parsing ignores
// what it does not know, so a later field never breaks an older Photos.
std::string to_text(const Develop& d);
std::optional<Develop> from_text(std::string_view text);

// "Rotated, cropped, exposure +10" -- for the drawer and undo labels.
std::string describe(const Develop& d);

// ── geometry ────────────────────────────────────────────────────────────────
struct Size { double w = 0, h = 0; };
// The picture after flip + turns (+ straighten keeps the size): w x h of a
// `w` x `h` original, before the crop.
Size turned(double w, double h, const Develop& d);
// How much straightening zooms in so the rotated picture fills its frame.
double straighten_zoom(double w, double h, double degrees);
// The final picture's size (turned, then cropped).
Size out_size(double w, double h, const Develop& d);

// A crop box of `aspect` (w / h of the RESULT, 0 = free: the whole picture),
// as big as fits, centred, in a picture of size `pic`.
void fit_crop(Develop& d, Size pic, double aspect);

// ── tone ────────────────────────────────────────────────────────────────────
// Built once per Develop, then run per pixel (8-bit, straight alpha or
// opaque: photos are opaque).
struct Tone {
    std::array<std::uint8_t, 256> curve{};   // exposure + contrast
    double sat = 1;                          // saturation factor
    double warm_r = 1, warm_b = 1;           // warmth gains
    bool   identity = true;
    void apply(std::uint8_t& r, std::uint8_t& g, std::uint8_t& b) const;
};
Tone make_tone(const Develop& d);

}  // namespace photos::model::develop
