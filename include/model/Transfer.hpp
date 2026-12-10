#pragma once
// model/Transfer -- s020. Import (copy photos in from a card / phone /
// folder) and export (write copies out, resized or converted). GTK-free;
// the pixels of an export are the UI's (src/Develop.cpp).
//
// IMPORT copies, never moves: the card keeps its photos until you wipe it in
// the camera. Each photo lands in the library folder you pick, in a folder
// by its date (2026/2026-08-14, or 2026/08, or one "Import 2026-12-10"
// folder, or straight in). A photo the library already has -- the same file
// name and size -- is skipped, so importing the same card twice copies only
// what is new. Names already taken get " (2)". Imported files are new photos
// (not an undo step); nothing on the card is touched, so nothing is lost.
//
// EXPORT writes the selected photos as new files in a folder you pick:
// JPEG (quality) or PNG or the photo's own kind, at a long side you pick
// (never blown up), with the s016 edit applied or not, named by the s013
// pattern. The copies carry no camera metadata -- the location stays home.

#include "model/Library.hpp"
#include "model/FileOps.hpp"

#include <set>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model::transfer {

// ── import ──────────────────────────────────────────────────────────────────
enum class Layout { ByDay, ByMonth, OneFolder, Flat };
struct LayoutChoice { Layout layout; std::string label; };
const std::vector<LayoutChoice>& layouts();

struct Source {
    std::string path, name;
    long long bytes = 0;
    std::string taken;   // "YYYY-MM-DD HH:MM" (EXIF, else the file's time)
};

// Every photo file under `root` (recursing; hidden folders skipped), oldest first.
std::vector<Source> find_sources(const std::string& root, std::stop_token stop = {});
// The folder (relative to the library folder) a photo goes in. `today` is
// "YYYY-MM-DD" (for OneFolder). "" = straight in.
std::string folder_for(const Source& s, Layout layout, std::string_view today);

std::string import_key(std::string_view name, long long bytes);   // "IMG_1.JPG|123456"
struct ImportPlan {
    std::vector<files::Move> copies;   // from (card) -> to (library)
    std::vector<std::string> skipped;  // source paths already in the library
    long long bytes = 0;               // of the copies
};
ImportPlan plan_import(const std::vector<Source>& sources, const std::string& dest_root, Layout layout,
                       std::string_view today, const std::set<std::string>& already, const files::Exists& exists);
// Copy one file (folders made as needed; never over a file). False + why.
bool copy_file(const std::string& from, const std::string& to, std::string* why = nullptr);

// ── export ──────────────────────────────────────────────────────────────────
enum class Format { Jpeg, Png, Original };
struct ExportOptions {
    Format format = Format::Jpeg;
    int    long_side = 0;          // 0 = full size
    int    quality = 92;           // JPEG, 50..100
    bool   apply_edits = true;
    std::string pattern = "{name}";   // s013 tokens; the extension follows the format
};
const std::vector<int>& long_sides();   // 0, 3840, 2560, 2048, 1600, 1080
// The size a `w` x `h` photo is written at (never larger than it is).
std::pair<int, int> export_size(int w, int h, int long_side);
// ".jpg" / ".png" for a photo and the options.
std::string export_ext(const Photo& p, const ExportOptions& o);
std::vector<files::Move> plan_export(const std::vector<const Photo*>& photos, const std::string& folder,
                                     const ExportOptions& o, const files::Exists& exists);

}  // namespace photos::model::transfer
