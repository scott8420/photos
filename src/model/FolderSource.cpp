#include "model/FolderSource.hpp"
#include "model/Xmp.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

// model/FolderSource.cpp -- the folder walk, the EXIF date, the words. No GTK.

namespace photos::model {

namespace fs = std::filesystem;

namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }

bool ends_with_ci(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (std::size_t i = 0; i < suffix.size(); ++i)
        if (lower(s[s.size() - suffix.size() + i]) != suffix[i]) return false;
    return true;
}

// The EXIF reader: enough TIFF to read a handful of tags. Every read is
// bounds-checked against the buffer; a broken file yields less, never a crash.
struct Tiff {
    std::string_view b;   // starts at the TIFF header
    bool le = true;
    bool ok(std::size_t at, std::size_t n) const { return at <= b.size() && n <= b.size() - at; }
    std::uint16_t u16(std::size_t at) const {
        const auto x = std::uint8_t(b[at]), y = std::uint8_t(b[at + 1]);
        return le ? std::uint16_t(x | (y << 8)) : std::uint16_t((x << 8) | y);
    }
    std::uint32_t u32(std::size_t at) const {
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const std::uint32_t c = std::uint8_t(b[at + (le ? 3 - i : i)]);
            v = (v << 8) | c;
        }
        return v;
    }
    struct Entry { std::uint16_t tag = 0, type = 0; std::uint32_t count = 0; std::size_t at = 0; };
    // An entry's data: inline when it fits in four bytes, else at its offset.
    std::size_t data(const Entry& e, std::size_t unit) const {
        return std::size_t(e.count) * unit <= 4 ? e.at + 8 : u32(e.at + 8);
    }
    std::string ascii(const Entry& e) const {
        if (e.type != 2 || e.count == 0 || e.count > 256) return {};
        const auto at = data(e, 1);
        if (!ok(at, e.count)) return {};
        std::string s(b.substr(at, e.count));
        while (!s.empty() && (s.back() == '\0' || s.back() == ' ')) s.pop_back();
        if (const auto z = s.find('\0'); z != std::string::npos) s.resize(z);
        return s;
    }
    std::uint32_t integer(const Entry& e) const {   // SHORT or LONG, first value
        if (e.count == 0) return 0;
        if (e.type == 3) return u16(e.at + 8);
        if (e.type == 4) return u32(e.at + 8);
        return 0;
    }
    std::pair<std::uint32_t, std::uint32_t> rational(const Entry& e) const {
        if (e.type != 5 || e.count == 0) return {0, 0};
        const auto at = data(e, 8);
        if (!ok(at, 8)) return {0, 0};
        return {u32(at), u32(at + 4)};
    }
    // The i-th RATIONAL (5) or SRATIONAL (10) of an entry, as a double.
    // s005: also DOUBLE (12), which some writers (Pillow) use instead.
    std::optional<double> rat(const Entry& e, std::size_t i = 0) const {
        if (e.type == 12 && e.count > i) {
            const auto at = u32(e.at + 8) + i * 8;
            if (!ok(at, 8)) return std::nullopt;
            std::uint64_t v = 0;
            for (int k = 0; k < 8; ++k) v = (v << 8) | std::uint8_t(b[at + (le ? 7 - k : k)]);
            double d;
            std::memcpy(&d, &v, sizeof d);
            return std::isfinite(d) ? std::optional<double>(d) : std::nullopt;
        }
        if ((e.type != 5 && e.type != 10) || e.count <= i) return std::nullopt;
        const auto at = data(e, 8) + i * 8;
        if (!ok(at, 8)) return std::nullopt;
        const auto n = u32(at), d = u32(at + 4);
        if (d == 0) return std::nullopt;
        if (e.type == 10) return double(std::int32_t(n)) / double(std::int32_t(d));
        return double(n) / d;
    }
    std::vector<Entry> ifd(std::size_t at) const {
        std::vector<Entry> out;
        if (!ok(at, 2)) return out;
        const std::size_t n = u16(at);
        for (std::size_t i = 0; i < n && i < 512; ++i) {
            const std::size_t e = at + 2 + i * 12;
            if (!ok(e, 12)) break;
            out.push_back({u16(e), u16(e + 2), u32(e + 4), e});
        }
        return out;
    }
};

}  // namespace

std::optional<ExifRead> jpeg_exif(std::string_view b) {
    if (b.size() < 4 || std::uint8_t(b[0]) != 0xFF || std::uint8_t(b[1]) != 0xD8) return std::nullopt;
    std::size_t at = 2;
    while (at + 4 <= b.size()) {
        if (std::uint8_t(b[at]) != 0xFF) return std::nullopt;
        const auto marker = std::uint8_t(b[at + 1]);
        if (marker == 0xDA || marker == 0xD9) return std::nullopt;   // pixels: no EXIF before them
        const std::size_t len = (std::uint8_t(b[at + 2]) << 8) | std::uint8_t(b[at + 3]);
        if (len < 2) return std::nullopt;
        if (marker == 0xE1 && len >= 8 && at + 10 <= b.size() &&
            b.substr(at + 4, 6) == std::string_view("Exif\0\0", 6)) {
            const std::size_t start = at + 10;
            const std::size_t end = std::min(b.size(), at + 2 + len);
            if (start + 8 > end) return std::nullopt;
            Tiff t{b.substr(start, end - start)};
            if (t.b.substr(0, 2) == "II") t.le = true;
            else if (t.b.substr(0, 2) == "MM") t.le = false;
            else return std::nullopt;

            ExifRead r;
            std::string make, model, date, original;
            std::uint32_t sub = 0, gps = 0;
            for (const auto& e : t.ifd(t.u32(4))) {
                switch (e.tag) {
                case 0x010E: r.description = t.ascii(e); break;
                case 0x010F: make = t.ascii(e); break;
                case 0x0110: model = t.ascii(e); break;
                case 0x0112: if (auto o = t.integer(e); o >= 1 && o <= 8) r.orientation = int(o); break;
                case 0x011A: if (auto v = t.rat(e)) r.dpi = int(*v + 0.5); break;
                case 0x0131: r.software = t.ascii(e); break;
                case 0x0132: date = t.ascii(e); break;
                case 0x013B: r.artist = t.ascii(e); break;
                case 0x8298: r.copyright = t.ascii(e); break;
                case 0x8769: sub = t.integer(e); break;
                case 0x8825: gps = t.integer(e); break;
                }
            }
            if (gps) {   // GPS IFD: refs + degrees/minutes/seconds
                char lat_ref = 'N', lon_ref = 'E';
                int alt_ref = 0;
                std::optional<double> la, lo, al;
                auto dms = [&](const Tiff::Entry& e) -> std::optional<double> {
                    auto d = t.rat(e, 0), m = t.rat(e, 1), sec = t.rat(e, 2);
                    if (!d) return std::nullopt;
                    return *d + m.value_or(0) / 60.0 + sec.value_or(0) / 3600.0;
                };
                for (const auto& e : t.ifd(gps)) {
                    switch (e.tag) {
                    case 1: if (auto a = t.ascii(e); !a.empty()) lat_ref = a[0]; break;
                    case 2: la = dms(e); break;
                    case 3: if (auto a = t.ascii(e); !a.empty()) lon_ref = a[0]; break;
                    case 4: lo = dms(e); break;
                    case 5: if (e.type == 1 && e.count >= 1) alt_ref = std::uint8_t(t.b[e.at + 8]); break;
                    case 6: al = t.rat(e); break;
                    }
                }
                if (la && lo) {
                    r.has_gps = true;
                    r.lat = (lat_ref == 'S' ? -1 : 1) * *la;
                    r.lon = (lon_ref == 'W' ? -1 : 1) * *lo;
                    r.alt = (alt_ref == 1 ? -1 : 1) * al.value_or(0);
                }
            }
            if (sub)
                for (const auto& e : t.ifd(sub)) {
                    switch (e.tag) {
                    case 0x9003: original = t.ascii(e); break;
                    case 0x829A: {   // ExposureTime
                        if (const auto v = t.rat(e); v && *v > 0) {
                            char buf[32];
                            if (*v < 1) std::snprintf(buf, sizeof buf, "1/%u", unsigned(1.0 / *v + 0.5));
                            else std::snprintf(buf, sizeof buf, "%g s", *v);
                            r.shutter = buf;
                        }
                        break;
                    }
                    case 0x829D: if (const auto v = t.rat(e)) r.aperture = *v; break;
                    case 0x8827: r.iso = int(t.integer(e)); break;
                    case 0x920A: if (const auto v = t.rat(e)) r.focal_mm = int(*v + 0.5); break;
                    case 0xA434: r.lens = t.ascii(e); break;
                    case 0x9204:
                        if (auto v = t.rat(e)) {
                            char buf[24];
                            if (std::abs(*v) < 0.05) std::snprintf(buf, sizeof buf, "0 EV");
                            else std::snprintf(buf, sizeof buf, "%+.1f EV", *v);
                            r.exposure_bias = buf;
                        }
                        break;
                    case 0x8822: {
                        static const char* kProg[] = {"", "Manual", "Program", "Aperture priority",
                                                      "Shutter priority", "Creative", "Action",
                                                      "Portrait", "Landscape"};
                        const auto v = t.integer(e);
                        if (v >= 1 && v <= 8) r.program = kProg[v];
                        break;
                    }
                    case 0x9207: {
                        static const char* kMeter[] = {"", "Average", "Centre-weighted", "Spot",
                                                       "Multi-spot", "Matrix", "Partial"};
                        const auto v = t.integer(e);
                        if (v >= 1 && v <= 6) r.metering = kMeter[v];
                        break;
                    }
                    case 0x9209: {
                        const auto v = t.integer(e);
                        r.flash = (v & 1) ? "Fired" : "Did not fire";
                        break;
                    }
                    case 0xA001: {
                        const auto v = t.integer(e);
                        r.colour_space = v == 1 ? "sRGB" : v == 2 ? "Adobe RGB" : v == 0xFFFF ? "Uncalibrated" : "";
                        break;
                    }
                    case 0xA403: r.white_balance = t.integer(e) == 1 ? "Manual" : "Auto"; break;
                    case 0xA405: r.focal_35 = int(t.integer(e)); break;
                    }
                }
            r.taken = taken_from_exif_text(original);
            if (!r.taken) r.taken = taken_from_exif_text(date);
            // "Canon" + "Canon EOS R5" -> "Canon EOS R5"; "FUJIFILM" + "X-T5" -> "FUJIFILM X-T5".
            const auto first = make.substr(0, make.find(' '));
            if (make.empty() || (!first.empty() && model.rfind(first, 0) == 0)) r.camera = model;
            else r.camera = model.empty() ? make : make + " " + model;
            return r;
        }
        at += 2 + len;
    }
    return std::nullopt;
}

std::optional<std::string> jpeg_exif_taken(std::string_view bytes) {
    if (auto r = jpeg_exif(bytes)) return r->taken;
    return std::nullopt;
}

std::optional<ImageInfo> image_info(std::string_view b) {
    auto u8 = [&](std::size_t at) { return int(std::uint8_t(b[at])); };
    auto be16 = [&](std::size_t at) { return (u8(at) << 8) | u8(at + 1); };
    auto be32 = [&](std::size_t at) { return (std::uint32_t(be16(at)) << 16) | std::uint32_t(be16(at + 2)); };
    auto le16 = [&](std::size_t at) { return u8(at) | (u8(at + 1) << 8); };
    auto le32 = [&](std::size_t at) { return std::uint32_t(le16(at)) | (std::uint32_t(le16(at + 2)) << 16); };
    ImageInfo r;
    if (b.size() >= 26 && b.substr(0, 8) == std::string_view("\x89PNG\r\n\x1a\n", 8) && b.substr(12, 4) == "IHDR") {
        r.format = "PNG";
        r.width = int(be32(16));
        r.height = int(be32(20));
        r.bits = u8(24);
        switch (u8(25)) {
        case 0: r.channels = 1; r.colour = "Greyscale"; break;
        case 2: r.channels = 3; r.colour = "RGB"; break;
        case 3: r.channels = 1; r.colour = "Indexed"; break;   // palette: bits per index
        case 4: r.channels = 2; r.colour = "Greyscale + alpha"; break;
        case 6: r.channels = 4; r.colour = "RGBA"; break;
        }
        return r;
    }
    if (b.size() >= 11 && (b.substr(0, 6) == "GIF87a" || b.substr(0, 6) == "GIF89a")) {
        r.format = "GIF";
        r.width = le16(6);
        r.height = le16(8);
        r.bits = 8;
        r.channels = 1;
        r.colour = "Indexed";
        return r;
    }
    if (b.size() >= 30 && b.substr(0, 2) == "BM") {
        r.format = "BMP";
        r.width = int(le32(18));
        r.height = std::abs(int(std::int32_t(le32(22))));
        const int bpp = le16(28);
        if (bpp <= 8) { r.bits = bpp; r.channels = 1; r.colour = "Indexed"; }
        else { r.bits = 8; r.channels = bpp / 8; r.colour = bpp == 32 ? "RGBA" : "RGB"; }
        return r;
    }
    if (b.size() >= 30 && b.substr(0, 4) == "RIFF" && b.substr(8, 4) == "WEBP") {
        r.format = "WebP";
        r.bits = 8;
        const auto chunk = b.substr(12, 4);
        if (chunk == "VP8X") {
            const bool alpha = (u8(20) & 0x10) != 0;
            r.channels = alpha ? 4 : 3;
            r.colour = alpha ? "RGBA" : "RGB";
            r.width = 1 + int(u8(24) | (u8(25) << 8) | (u8(26) << 16));
            r.height = 1 + int(u8(27) | (u8(28) << 8) | (u8(29) << 16));
        } else if (chunk == "VP8L") {
            const std::uint32_t v = le32(21);
            r.width = 1 + int(v & 0x3FFF);
            r.height = 1 + int((v >> 14) & 0x3FFF);
            r.channels = (v >> 28) & 1 ? 4 : 3;
            r.colour = r.channels == 4 ? "RGBA" : "RGB";
        } else {   // "VP8 " lossy
            r.channels = 3;
            r.colour = "RGB";
            r.width = le16(26) & 0x3FFF;
            r.height = le16(28) & 0x3FFF;
        }
        return r;
    }
    if (b.size() >= 4 && u8(0) == 0xFF && u8(1) == 0xD8) {
        std::size_t at = 2;
        while (at + 10 <= b.size() && u8(at) == 0xFF) {
            const auto m = u8(at + 1);
            if (m == 0xD9 || m == 0xDA) break;
            const bool sof = m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC;
            if (sof) {
                r.format = "JPEG";
                r.bits = u8(at + 4);
                r.height = be16(at + 5);
                r.width = be16(at + 7);
                r.channels = u8(at + 9);
                r.colour = r.channels == 1 ? "Greyscale" : r.channels == 4 ? "CMYK" : "RGB";
                return r;
            }
            const std::size_t len = std::size_t(be16(at + 2));
            if (len < 2) break;
            at += 2 + len;
        }
    }
    return std::nullopt;
}

std::optional<std::pair<int, int>> image_size(std::string_view b) {
    auto be16 = [&](std::size_t at) { return (std::uint8_t(b[at]) << 8) | std::uint8_t(b[at + 1]); };
    auto be32 = [&](std::size_t at) { return (std::uint32_t(be16(at)) << 16) | std::uint32_t(be16(at + 2)); };
    if (b.size() >= 24 && b.substr(0, 8) == std::string_view("\x89PNG\r\n\x1a\n", 8) && b.substr(12, 4) == "IHDR")
        return std::pair{int(be32(16)), int(be32(20))};
    if (b.size() >= 10 && (b.substr(0, 6) == "GIF87a" || b.substr(0, 6) == "GIF89a"))
        return std::pair{std::uint8_t(b[6]) | (std::uint8_t(b[7]) << 8), std::uint8_t(b[8]) | (std::uint8_t(b[9]) << 8)};
    if (b.size() >= 4 && std::uint8_t(b[0]) == 0xFF && std::uint8_t(b[1]) == 0xD8) {
        std::size_t at = 2;
        while (at + 9 <= b.size() && std::uint8_t(b[at]) == 0xFF) {
            const auto m = std::uint8_t(b[at + 1]);
            if (m == 0xD9 || m == 0xDA) break;
            const bool sof = m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC;
            if (sof) return std::pair{be16(at + 7), be16(at + 5)};
            const std::size_t len = be16(at + 2);
            if (len < 2) break;
            at += 2 + len;
        }
    }
    return std::nullopt;
}

namespace {

std::uint8_t hashed(std::uint32_t h, int shift, int lo, int span) {
    return std::uint8_t(lo + int((h >> shift) & 0xff) * span / 255);
}

}  // namespace

bool is_photo_file(std::string_view name) {
    static constexpr std::array<std::string_view, 11> kExt{
        ".jpg", ".jpeg", ".png", ".webp", ".gif", ".heic", ".heif",
        ".avif", ".tif", ".tiff", ".bmp"};
    for (auto e : kExt) if (ends_with_ci(name, e)) return true;
    return false;
}

std::optional<std::string> taken_from_exif_text(std::string_view s) {
    // "YYYY:MM:DD HH:MM:SS"
    if (s.size() < 16) return std::nullopt;
    for (int i : {0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15})
        if (s[i] < '0' || s[i] > '9') return std::nullopt;
    if (s[4] != ':' || s[7] != ':' || s[13] != ':') return std::nullopt;
    if (s.substr(0, 4) == "0000") return std::nullopt;   // cameras with no clock set
    std::string out(s.substr(0, 16));
    out[4] = '-';
    out[7] = '-';
    out[10] = ' ';
    return out;
}


std::string taken_from_time(std::time_t t) {
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
    return buf;
}

std::string tilde(std::string_view path, std::string_view home) {
    while (home.size() > 1 && home.back() == '/') home.remove_suffix(1);
    if (home.empty() || home == "/") return std::string(path);
    if (path == home) return "~";
    if (path.size() > home.size() && path.substr(0, home.size()) == home && path[home.size()] == '/')
        return "~" + std::string(path.substr(home.size()));
    return std::string(path);
}

std::string pretty_size(std::uintmax_t n) {
    char buf[32];
    if (n < 1024) std::snprintf(buf, sizeof buf, "%ju bytes", n);
    else if (n < 1024 * 1024) std::snprintf(buf, sizeof buf, "%.0f KB", n / 1024.0);
    else if (n < 1024ull * 1024 * 1024) std::snprintf(buf, sizeof buf, "%.1f MB", n / (1024.0 * 1024));
    else std::snprintf(buf, sizeof buf, "%.2f GB", n / (1024.0 * 1024 * 1024));
    return buf;
}

std::string load_root(const std::string& file) {
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}

bool save_root(const std::string& file, const std::string& root) {
    std::error_code ec;
    fs::create_directories(fs::path(file).parent_path(), ec);
    const std::string tmp = file + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!(out << root << '\n')) return false;
    }
    fs::rename(tmp, file, ec);
    return !ec;
}

FolderSource::FolderSource(std::string root, ScanOptions opt, std::string home)
    : m_root(std::move(root)), m_home(std::move(home)), m_opt(opt) {
    while (m_root.size() > 1 && m_root.back() == '/') m_root.pop_back();
}

std::string FolderSource::describe() const { return tilde(m_root, m_home); }

std::vector<Photo> FolderSource::photos() const {
    std::vector<Photo> out;
    std::error_code ec;
    if (!fs::is_directory(m_root, ec)) return out;

    auto opts = fs::directory_options::skip_permission_denied;
    fs::recursive_directory_iterator it(m_root, opts, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        if (m_opt.stop.stop_requested()) break;
        const auto& entry = *it;
        const std::string name = entry.path().filename().string();
        const bool dot = !name.empty() && name[0] == '.';
        std::error_code e2;
        if (entry.is_directory(e2)) {
            if ((dot && !m_opt.hidden) || !m_opt.recurse) it.disable_recursion_pending();
            continue;
        }
        if (dot && !m_opt.hidden) continue;
        if (!entry.is_regular_file(e2) || !is_photo_file(name)) continue;

        Photo p;
        p.path = entry.path().string();
        p.id = p.path;                      // the path is the stable id
        p.folder = entry.path().parent_path().string();
        p.name = name;
        p.exif.bytes = static_cast<long long>(entry.file_size(e2));
        if (e2) p.exif.bytes = 0;

        std::optional<std::string> taken;
        const bool jpeg = ends_with_ci(name, ".jpg") || ends_with_ci(name, ".jpeg");
        if (jpeg || ends_with_ci(name, ".png") || ends_with_ci(name, ".gif") ||
            ends_with_ci(name, ".webp") || ends_with_ci(name, ".bmp")) {
            std::ifstream in(p.path, std::ios::binary);
            std::string head(jpeg ? 64 * 1024 + 16 : 64, '\0');
            in.read(head.data(), std::streamsize(head.size()));
            head.resize(std::size_t(in.gcount()));
            int orientation = 1;
            if (jpeg)
                if (auto x = jpeg_exif(head)) {
                    taken = x->taken;
                    orientation = x->orientation;
                    p.exif.camera = x->camera;
                    p.exif.lens = x->lens;
                    p.exif.aperture = x->aperture;
                    p.exif.shutter = x->shutter;
                    p.exif.iso = x->iso;
                    p.exif.focal_mm = x->focal_mm;
                    // s005
                    p.exif.orientation = x->orientation;
                    p.exif.software = x->software;
                    p.exif.flash = x->flash;
                    p.exif.white_balance = x->white_balance;
                    p.exif.exposure_bias = x->exposure_bias;
                    p.exif.program = x->program;
                    p.exif.metering = x->metering;
                    p.exif.colour_space = x->colour_space;
                    p.exif.focal_35 = x->focal_35;
                    p.exif.dpi = x->dpi;
                    p.exif.has_gps = x->has_gps;
                    p.exif.lat = x->lat;
                    p.exif.lon = x->lon;
                    p.exif.alt = x->alt;
                    p.author = x->artist;          // a sidecar, read below, wins
                    p.copyright = x->copyright;
                    p.description = x->description;
                }
            if (auto info = image_info(head)) {
                p.width = info->width;
                p.height = info->height;
                p.exif.format = info->format;
                p.exif.bits = info->bits;
                p.exif.channels = info->channels;
                p.exif.colour = info->colour;
                if (orientation >= 5) std::swap(p.width, p.height);   // turned a quarter: as shown
            }
        }
        {   // s005: when the file was last changed (shown; also the date fallback)
            const auto ft = entry.last_write_time(e2);
            if (!e2) {
                const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(ft);
                p.exif.modified = taken_from_time(std::chrono::system_clock::to_time_t(sys));
            }
        }
        // s005: an .xmp sidecar (Photos' own or another app's) says what the
        // user set last: title, tags, rating... It wins over the EXIF.
        xmp::read_sidecar_into(p);
        if (!taken) {
            const auto ft = entry.last_write_time(e2);
            if (!e2) {
                const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(ft);
                taken = taken_from_time(std::chrono::system_clock::to_time_t(sys));
            }
        }
        p.taken = taken.value_or("");

        std::uint32_t h = 2166136261u;
        for (unsigned char c : p.path) h = (h ^ c) * 16777619u;
        p.top    = {hashed(h, 0, 70, 90),  hashed(h, 8, 80, 90),  hashed(h, 16, 100, 90)};
        p.bottom = {hashed(h, 24, 20, 40), hashed(h, 4, 20, 40),  hashed(h, 12, 35, 50)};

        out.push_back(std::move(p));
        if (out.size() >= m_opt.limit) break;
    }
    return out;
}

}  // namespace photos::model
