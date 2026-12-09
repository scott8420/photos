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

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model {

struct Rgb { std::uint8_t r = 0, g = 0, b = 0; };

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
class Library {
public:
    void load(const PhotoSource& src);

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
    std::vector<Photo>  m_photos;
    std::vector<Folder> m_folders;
    std::string         m_source;
};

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
