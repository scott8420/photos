#pragma once
// model/FolderSource -- s003. The real PhotoSource: the image files under one
// folder (and its subfolders). GTK-free, like the rest of model/.
//
// What it reads, per file, with nothing but std::filesystem and a few bytes:
//   - the name, the folder, the size on disk;
//   - when it was taken: EXIF DateTimeOriginal for JPEGs (the camera's clock),
//     else the file's modified time (which is often the day it was copied --
//     why EXIF comes first);
//   - the pixel size (JPEG / PNG / GIF headers; EXIF orientation applied);
//   - the camera, lens and exposure from EXIF, for the info drawer;
//   - nothing else. Pixels are the UI's job (ThumbCache), off the UI thread.
//
// The placeholder colours are a quiet hash of the path, so each tile is still
// a distinct gradient for the moment before its pixels arrive.
//
// The scan is plain blocking I/O. The Shell runs it on a worker and hands the
// result to Library::load through ListSource, so the UI never waits on a disk.

#include "model/Library.hpp"

#include <stop_token>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace photos::model {

struct ScanOptions {
    bool        recurse = true;
    bool        hidden  = false;      // skip dot-files and dot-folders
    std::size_t limit   = 50000;      // stop counting past this many photos
    std::stop_token stop;             // stop requested -> the walk ends early
};

class FolderSource : public PhotoSource {
public:
    explicit FolderSource(std::string root, ScanOptions opt = {}, std::string home = {});
    std::string describe() const override;   // "~/Pictures"
    std::vector<Photo> photos() const override;
    const std::string& root() const { return m_root; }

private:
    std::string m_root, m_home;
    ScanOptions m_opt;
};

// A source that hands back photos already gathered (by a worker's scan).
class ListSource : public PhotoSource {
public:
    ListSource(std::string what, std::vector<Photo> photos)
        : m_what(std::move(what)), m_photos(std::move(photos)) {}
    std::string describe() const override { return m_what; }
    std::vector<Photo> photos() const override { return m_photos; }

private:
    std::string m_what;
    std::vector<Photo> m_photos;
};

// The folder Photos shows, kept between runs: one line in a plain file (the UI
// resolves the XDG path). "" when there is no file yet.
std::string load_root(const std::string& file);
bool save_root(const std::string& file, const std::string& root);

// ".jpg", ".JPEG", ".png", ".webp", ".heic", ... (case-insensitive).
bool is_photo_file(std::string_view name);

// "2026:08:14 10:22:31" (EXIF) -> "2026-08-14 10:22"; nullopt if malformed.
std::optional<std::string> taken_from_exif_text(std::string_view s);

// Local time as "YYYY-MM-DD HH:MM".
std::string taken_from_time(std::time_t t);

// What a JPEG's EXIF says, from its first bytes (nullopt: no EXIF block).
struct ExifRead {
    std::optional<std::string> taken;   // DateTimeOriginal, else DateTime
    int orientation = 1;                // 1..8; 5..8 are turned a quarter
    std::string camera, lens, shutter;  // "Canon EOS R5", "RF24-70mm F2.8 L", "1/250"
    double aperture = 0;
    int iso = 0, focal_mm = 0;
    // s005 -- the rest the drawer shows, and what seeds author / copyright /
    // description when no sidecar says otherwise.
    std::string software, artist, copyright, description;
    std::string flash, white_balance, exposure_bias, program, metering, colour_space;
    int focal_35 = 0, dpi = 0;
    bool has_gps = false;
    double lat = 0, lon = 0, alt = 0;
};
std::optional<ExifRead> jpeg_exif(std::string_view bytes);
std::optional<std::string> jpeg_exif_taken(std::string_view bytes);   // just .taken

// Pixel size from the first bytes of a JPEG (SOF), PNG (IHDR) or GIF.
std::optional<std::pair<int, int>> image_size(std::string_view bytes);

// s005 -- the format and the pixels' depth, from the same first bytes:
// JPEG (SOF precision + components), PNG (IHDR depth + colour type), GIF,
// BMP (bits per pixel), WebP (8-bit; alpha from VP8X). nullopt: not known.
struct ImageInfo {
    std::string format;     // "JPEG", "PNG", ...
    int width = 0, height = 0;
    int bits = 0;           // per channel
    int channels = 0;
    std::string colour;     // "RGB", "RGBA", "Greyscale", "Indexed", "CMYK"
};
std::optional<ImageInfo> image_info(std::string_view bytes);

// "~/Pictures" when `path` is under `home`, else the path unchanged.
std::string tilde(std::string_view path, std::string_view home);

// "3.2 MB", "840 KB", "12 bytes".
std::string pretty_size(std::uintmax_t bytes);

}  // namespace photos::model
