#include "model/Develop.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <sstream>
#include <vector>

// model/Develop.cpp -- the numbers of a non-destructive edit. See the header.

namespace photos::model::develop {

Develop clamped(Develop d) {
    d.turns = ((d.turns % 4) + 4) % 4;
    d.straighten = std::clamp(d.straighten, -kMaxStraighten, kMaxStraighten);
    for (int* v : {&d.exposure, &d.contrast, &d.saturation, &d.warmth}) *v = std::clamp(*v, -100, 100);
    d.crop_w = std::clamp(d.crop_w, kMinCrop, 1.0);
    d.crop_h = std::clamp(d.crop_h, kMinCrop, 1.0);
    d.crop_x = std::clamp(d.crop_x, 0.0, 1.0 - d.crop_w);
    d.crop_y = std::clamp(d.crop_y, 0.0, 1.0 - d.crop_h);
    // Text round-trips at 4 decimals; keep the numbers there so a parsed
    // edit compares equal to the one written.
    auto r4 = [](double v) { return std::round(v * 10000) / 10000; };
    d.crop_x = r4(d.crop_x); d.crop_y = r4(d.crop_y); d.crop_w = r4(d.crop_w); d.crop_h = r4(d.crop_h);
    d.straighten = std::round(d.straighten * 100) / 100;
    if (d.crop_w >= 0.99995 && d.crop_h >= 0.99995) { d.crop_x = d.crop_y = 0; d.crop_w = d.crop_h = 1; }
    return d;
}

namespace {
std::string num(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.4f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s == "-0" ? "0" : s;
}
}  // namespace

std::string to_text(const Develop& in) {
    const auto d = clamped(in);
    std::string o;
    auto add = [&](const std::string& k, const std::string& v) { o += (o.empty() ? "" : " ") + k + "=" + v; };
    if (d.turns) add("turns", std::to_string(d.turns));
    if (d.flip) add("flip", "1");
    if (d.cropped()) add("crop", num(d.crop_x) + "," + num(d.crop_y) + "," + num(d.crop_w) + "," + num(d.crop_h));
    if (d.straighten != 0) add("straighten", num(d.straighten));
    if (d.exposure) add("exposure", std::to_string(d.exposure));
    if (d.contrast) add("contrast", std::to_string(d.contrast));
    if (d.saturation) add("saturation", std::to_string(d.saturation));
    if (d.warmth) add("warmth", std::to_string(d.warmth));
    return o;
}

std::optional<Develop> from_text(std::string_view text) {
    Develop d;
    std::istringstream in{std::string(text)};
    std::string word;
    bool any = false;
    while (in >> word) {
        const auto eq = word.find('=');
        if (eq == std::string::npos) continue;
        const auto k = word.substr(0, eq), v = word.substr(eq + 1);
        try {
            if (k == "turns") d.turns = std::stoi(v);
            else if (k == "flip") d.flip = v == "1" || v == "true";
            else if (k == "crop") {
                std::vector<double> n;
                std::istringstream parts(v);
                std::string p;
                while (std::getline(parts, p, ',')) n.push_back(std::stod(p));
                if (n.size() != 4) continue;
                d.crop_x = n[0]; d.crop_y = n[1]; d.crop_w = n[2]; d.crop_h = n[3];
            }
            else if (k == "straighten") d.straighten = std::stod(v);
            else if (k == "exposure") d.exposure = std::stoi(v);
            else if (k == "contrast") d.contrast = std::stoi(v);
            else if (k == "saturation") d.saturation = std::stoi(v);
            else if (k == "warmth") d.warmth = std::stoi(v);
            else continue;
            any = true;
        } catch (...) { continue; }
    }
    if (!any && !text.empty() && text.find_first_not_of(" \t\n") != std::string_view::npos) return std::nullopt;
    return clamped(d);
}

std::string describe(const Develop& d) {
    if (d.identity()) return "Original";
    std::vector<std::string> parts;
    if (d.turns || d.flip) parts.push_back(d.turns && d.flip ? "rotated, flipped" : d.turns ? "rotated" : "flipped");
    if (d.straighten != 0) parts.push_back("straightened");
    if (d.cropped()) parts.push_back("cropped");
    auto signed_ = [](int v) { return (v > 0 ? "+" : "") + std::to_string(v); };
    if (d.exposure) parts.push_back("exposure " + signed_(d.exposure));
    if (d.contrast) parts.push_back("contrast " + signed_(d.contrast));
    if (d.saturation == -100) parts.push_back("black and white");
    else if (d.saturation) parts.push_back("saturation " + signed_(d.saturation));
    if (d.warmth) parts.push_back("warmth " + signed_(d.warmth));
    std::string o;
    for (const auto& p : parts) o += (o.empty() ? "" : ", ") + p;
    o[0] = char(std::toupper(static_cast<unsigned char>(o[0])));
    return o;
}

Size turned(double w, double h, const Develop& d) {
    return (d.turns % 2) ? Size{h, w} : Size{w, h};
}

double straighten_zoom(double w, double h, double degrees) {
    const double a = std::abs(degrees) * std::numbers::pi / 180.0;
    if (a == 0 || w <= 0 || h <= 0) return 1;
    // The rotated picture must cover the w x h frame: the frame's corners,
    // turned back, must land inside the picture.
    const double c = std::cos(a), s = std::sin(a);
    return std::max((w * c + h * s) / w, (w * s + h * c) / h);
}

Size out_size(double w, double h, const Develop& d) {
    const auto t = turned(w, h, d);
    return {t.w * d.crop_w, t.h * d.crop_h};
}

void fit_crop(Develop& d, Size pic, double aspect) {
    if (aspect <= 0 || pic.w <= 0 || pic.h <= 0) {
        d.crop_x = d.crop_y = 0;
        d.crop_w = d.crop_h = 1;
        return;
    }
    double w = pic.w, h = pic.w / aspect;
    if (h > pic.h) { h = pic.h; w = pic.h * aspect; }
    d.crop_w = w / pic.w;
    d.crop_h = h / pic.h;
    d.crop_x = (1 - d.crop_w) / 2;
    d.crop_y = (1 - d.crop_h) / 2;
    d = clamped(d);
}

Tone make_tone(const Develop& d) {
    Tone t;
    t.identity = !d.toned();
    const double gain = std::pow(2.0, d.exposure / 50.0);   // ±100 -> ±2 EV
    const double c = d.contrast / 100.0;                      // -1..1
    for (int i = 0; i < 256; ++i) {
        double v = i / 255.0;
        // Exposure on (roughly) linear light, then back to sRGB-ish gamma.
        v = std::pow(std::pow(v, 2.2) * gain, 1 / 2.2);
        v = std::clamp(v, 0.0, 1.0);
        // Contrast: an S-curve around the middle (smooth, never clips hard).
        if (c > 0) {
            const double s = v * v * (3 - 2 * v);   // smoothstep
            v = v + (s - v) * c * 1.5;
        } else if (c < 0) {
            v = v + (0.5 - v) * (-c) * 0.5;
        }
        t.curve[std::size_t(i)] = std::uint8_t(std::clamp(std::lround(std::clamp(v, 0.0, 1.0) * 255), 0L, 255L));
    }
    t.sat = 1 + d.saturation / 100.0;   // 0 = grey, 2 = double
    t.warm_r = 1 + d.warmth / 400.0;
    t.warm_b = 1 - d.warmth / 400.0;
    return t;
}

void Tone::apply(std::uint8_t& r, std::uint8_t& g, std::uint8_t& b) const {
    if (identity) return;
    double R = curve[r], G = curve[g], B = curve[b];
    const double y = 0.2126 * R + 0.7152 * G + 0.0722 * B;
    R = y + (R - y) * sat;
    G = y + (G - y) * sat;
    B = y + (B - y) * sat;
    R *= warm_r;
    B *= warm_b;
    r = std::uint8_t(std::clamp(std::lround(R), 0L, 255L));
    g = std::uint8_t(std::clamp(std::lround(G), 0L, 255L));
    b = std::uint8_t(std::clamp(std::lround(B), 0L, 255L));
}

}  // namespace photos::model::develop
