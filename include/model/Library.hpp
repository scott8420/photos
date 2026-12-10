#pragma once
// model/Library -- what Photos knows about photos and folders. GTK-free.
//
// THE SEAM (CANON "Fixture data through the real seam"): every surface reads
// photos through PhotoSource. s001 plugs in FixtureSource -- 32 made-up photos
// in 5 folders, no files on disk. The real source (a folder scan) implements
// the same interface later, and the pages should not change by one line when
// it does. If they have to, the seam was drawn in the wrong place -- say so.
//
// Folders are not stored: they are derived from the photos' folder paths
// (folders_of), so a source only ever answers "which photos are there".

#include "model/Develop.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model {

struct Rgb { std::uint8_t r = 0, g = 0, b = 0; };

// s002 -- what the camera wrote. Read-only in Photos: the drawer shows it,
// nothing edits it. (Fixtures make it up; the real source reads EXIF.)
struct Exif {
    std::string camera;          // "Fujifilm X-T5" ("" = none, e.g. a screenshot)
    std::string lens;            // "XF 16-55mm F2.8"
    double      aperture = 0;    // f-number (0 = unknown)
    std::string shutter;         // "1/250"
    int         iso = 0;
    int         focal_mm = 0;
    long long   bytes = 0;       // file size
    // s005 -- the pixels and the rest of what the camera / file says.
    std::string format;          // "JPEG", "PNG", "GIF", "WebP", "BMP", ...
    int         bits = 0;        // bits per channel (8, 16; 0 = unknown)
    int         channels = 0;    // 1 grey, 2 grey+alpha, 3 RGB, 4 RGBA / CMYK
    std::string colour;          // "RGB", "Greyscale", "RGBA", "Indexed", "CMYK"
    std::string colour_space;    // EXIF ColorSpace: "sRGB", "Uncalibrated"
    int         orientation = 1; // EXIF 1..8
    std::string software;        // what last wrote the file
    std::string flash;           // "Fired", "Did not fire"
    std::string white_balance;   // "Auto", "Manual"
    std::string exposure_bias;   // "+0.7 EV"
    std::string program;         // exposure program: "Manual", "Aperture priority"
    std::string metering;        // "Matrix", "Centre-weighted", "Spot"
    int         focal_35 = 0;    // 35 mm equivalent
    int         dpi = 0;
    bool        has_gps = false;
    double      lat = 0, lon = 0, alt = 0;   // degrees (N / E positive), metres
    std::string modified;        // file mtime "YYYY-MM-DD HH:MM"
    std::string sidecar;         // s005: the .xmp read at scan time ("" = none)
    bool        sidecar_ours = false;   // written by Photos (so Photos may rewrite it)
    bool operator==(const Exif&) const = default;
};

// s002 -- what the USER can change about a photo: the metadata drawer edits
// exactly these, every change through the journal (model/Metadata.hpp). This
// is the journal's Value for the Library store; `taken` here mirrors
// Photo::taken (the one field that also moves the photo in the grid).
struct PhotoMeta {
    std::string title;
    std::string description;
    std::string taken;                 // "YYYY-MM-DD HH:MM"
    std::string place;
    std::string author;
    std::string copyright;             // s005
    std::vector<std::string> tags;     // sorted, unique, never empty strings
    int         rating = 0;            // -1..5 (0 = not rated, -1 = rejected: s009)
    develop::Develop develop;          // s016: the non-destructive edit (identity = none)
    bool operator==(const PhotoMeta&) const = default;
};

struct Photo {
    std::string id;        // stable within a source; never the row position
    std::string path;      // the file (fixtures: a path that does not exist)
    std::string folder;    // the folder path it lives in
    std::string name;      // file name, for the caption
    std::string taken;     // "YYYY-MM-DD HH:MM" -- sorts as text
    int width = 0, height = 0;
    // The placeholder a thumbnail paints until (or instead of) the pixels:
    // a two-stop gradient. Real photo apps show the average colour while the
    // thumbnail loads; fixtures have nothing else to show.
    Rgb top, bottom;
    // s002 -- the drawer's fields. `meta.taken` is unused: Photo::taken is it.
    std::string title, description, place, author, copyright;
    std::vector<std::string> tags;
    int  rating = 0;
    develop::Develop develop;   // s016
    Exif exif;
};

struct Folder {
    std::string path;
    std::string name;                    // last path component
    int count = 0;
    std::vector<std::string> cover_ids;  // up to four, newest first
    std::string newest;                  // the newest photo's `taken`
};

class PhotoSource {
public:
    virtual ~PhotoSource() = default;
    virtual std::string describe() const = 0;     // "Fixtures", "~/Pictures"
    virtual std::vector<Photo> photos() const = 0;
};

// s001's only source. Deterministic: the same 32 photos every run.
class FixtureSource : public PhotoSource {
public:
    std::string describe() const override { return "Fixtures"; }
    std::vector<Photo> photos() const override;
};

// The library: what a source returned, newest first, plus derived folders.
//
// s002: it is also the STORE the metadata journal writes through (the
// contract in model/Undo.hpp): Id = photo id, Value = PhotoMeta. Photos are
// never created or removed by a metadata verb, so put(id, nullopt) is ignored.
class Library {
public:
    using Id    = std::string;
    using Value = PhotoMeta;

    void load(const PhotoSource& src);

    // ── the journal's contract ──────────────────────────────────────────────
    std::optional<PhotoMeta> get(const Id& id) const;
    void put(const Id& id, const std::optional<PhotoMeta>& v);

    // ── the one-door guard (as model::Stones) ───────────────────────────────
    void set_door(std::function<bool()> open) { m_door = std::move(open); }
    int  strays() const { return m_strays; }
    // Applying saved edits at startup is not a user choice: say so, by scope.
    struct Loading {
        explicit Loading(Library& l) : m_l(l) { ++m_l.m_loading; }
        ~Loading() { --m_l.m_loading; }
        Library& m_l;
    };
    // Called after every put (the UI queues a repaint).
    void set_on_change(std::function<void()> f) { m_changed = std::move(f); }
    // True once since the last call if a put moved a photo (its date changed):
    // the grid must be rebuilt, not just the drawer repainted.
    bool take_reordered() { const bool r = m_reordered; m_reordered = false; return r; }

    // s011 -- photos leave (moved to the Trash) and come back (its undo).
    // Not a metadata write, so not through the journal's door: the Shell
    // keeps the trash steps beside the journal. remove() hands back what it
    // took, in library order; restore() puts photos back as they were.
    std::vector<Photo> remove(const std::vector<Id>& ids);
    void restore(std::vector<Photo> photos);
    // s013 -- a photo's file moved or was renamed: same id, new path (its
    // folder and name follow). Not a metadata write. False = no such photo.
    bool relocate(const Id& id, const std::string& new_path);
    const Photo* find_path(std::string_view path) const;

    // What the source said, before any edit (to know what was edited).
    std::optional<PhotoMeta> original(const Id& id) const;

    const std::vector<Photo>&  photos()  const { return m_photos; }
    const std::vector<Folder>& folders() const { return m_folders; }   // newest folder first
    const std::string&         source()  const { return m_source; }

    // Photos in one folder ("" = all), newest first.
    std::vector<const Photo*> in_folder(std::string_view folder) const;
    const Photo*  find(std::string_view id) const;
    const Folder* folder(std::string_view path) const;

    // "32 photos in 5 folders" / "1 photo in 1 folder" / "No photos yet".
    std::string summary() const;

private:
    void resort();

    std::vector<Photo>  m_photos;
    std::vector<Folder> m_folders;
    std::string         m_source;
    std::vector<std::pair<Id, PhotoMeta>> m_original;   // sorted by id
    int                    m_strays = 0;
    int                    m_loading = 0;
    bool                   m_reordered = false;
    std::function<bool()>  m_door;
    std::function<void()>  m_changed;
};

// A photo's editable part, and writing one back (taken included).
PhotoMeta meta_of(const Photo& p);
void      set_meta(Photo& p, const PhotoMeta& m);

// The folders a set of photos lives in (photos assumed newest first).
std::vector<Folder> folders_of(const std::vector<Photo>& photos);

// "Iceland 2026" from "/home/me/Pictures/Iceland 2026/".
std::string folder_name(std::string_view path);

// "Aug 14, 2026" from "2026-08-14 10:22" (empty in, empty out).
std::string pretty_date(std::string_view taken);

// The thumbnail zoom steps (px, the long side), smallest first.
const std::vector<int>& thumb_sizes();
inline constexpr int kDefaultThumbStep = 2;

}  // namespace photos::model
