#pragma once
// model/Dupes -- s019. Duplicates and near-duplicates. GTK-free.
//
// Two kinds:
//   IDENTICAL  -- the same bytes (the same size and the same 64-bit hash of
//                 the file; a copy made in Files, an import done twice).
//   LOOK ALIKE -- different files that show the same picture: a resized or
//                 re-saved copy, a phone's "edited" twin, the next frame of a
//                 burst. Found by a difference hash (dHash): the picture
//                 shrunk to 9 x 8 grey pixels, one bit per "is this pixel
//                 brighter than its right neighbour" -- 64 bits that barely
//                 move when a photo is scaled or recompressed. Two photos
//                 whose hashes differ in at most `max_distance` bits look
//                 alike.
//
// Each group suggests one photo to KEEP (the most pixels, then the biggest
// file, then rated / edited, then the plainest name -- not "IMG (2).jpg").
// The rest are the EXTRAS, which the page offers to move to the Trash
// (asked first, undoable -- s011's machinery). Nothing here touches a file.
//
// Hashing a whole library is slow the first time, so results are kept in
// ~/.cache/photos/hashes.tsv, one line per file: path, size, mtime, hashes.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model::dupes {

// FNV-1a 64 over the file's bytes. nullopt when it cannot be read.
std::optional<std::uint64_t> file_hash(const std::string& path);
// The dHash of a 9 x 8 grey picture (72 bytes, row by row).
std::uint64_t dhash(const std::uint8_t* grey9x8);
int distance(std::uint64_t a, std::uint64_t b);

struct Item {
    std::string id, name;
    long long bytes = 0;
    long long pixels = 0;          // width x height
    int  rating = 0;
    bool edited = false;           // has a non-destructive edit
    std::uint64_t exact = 0;       // file hash (0 = unknown)
    std::optional<std::uint64_t> look;   // dHash (none = could not decode)
};

struct Group {
    bool identical = false;              // every one the same bytes
    std::vector<std::string> ids;        // the keeper first, then the rest as given
    std::string keep;
};

// Groups of 2+, biggest first. `max_distance` 0..64 (0 = only identical).
std::vector<Group> find(const std::vector<Item>& items, int max_distance = 6);
// The one to keep, by the rules above.
std::string keep_of(const std::vector<const Item*>& items);
// Every id that is not a keeper.
std::vector<std::string> extras(const std::vector<Group>& groups);
// "4 groups · 7 extra photos (12.3 MB)"
std::string summary(const std::vector<Group>& groups, const std::map<std::string, long long>& bytes_by_id);
std::string human_bytes(long long n);

// ── the hash cache ──────────────────────────────────────────────────────────
struct Cached { long long size = 0, mtime = 0; std::uint64_t exact = 0; std::optional<std::uint64_t> look; };
using Cache = std::map<std::string, Cached>;   // by path
Cache parse_cache(std::string_view text);
std::string cache_text(const Cache& c);

}  // namespace photos::model::dupes
