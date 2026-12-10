#pragma once
// model/Xmp -- s005. The edits written INTO the photo's folder, as an .xmp
// sidecar beside each photo ("IMG_2040.jpg.xmp", darktable / digiKam's
// naming). GTK-free.
//
// Why a sidecar and not the photo itself: writing EXIF / XMP into a JPEG
// rewrites the photo file, and one bug there costs a photo. A sidecar is a
// small text file next to it that every serious photo app reads (darktable,
// digiKam, Lightroom, RawTherapee...), and deleting it undoes everything.
//
// The rules:
//   * READ any sidecar at scan time -- Photos' own or another app's -- for
//     title, description, tags, rating, date, place, author, copyright. They
//     win over the EXIF in the file.
//   * WRITE only a sidecar Photos wrote (it carries kCreator) or one that is
//     not there yet. Another app's sidecar (darktable keeps its edit history
//     in it) is never touched; those photos keep their edits in Photos' own
//     metadata.json instead.
//   * Write only what changed (SidecarSync remembers what each photo's
//     sidecar says), atomically (tmp + rename).

#include "model/Library.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model::xmp {

inline constexpr const char* kCreator = "io.github.scott8420.Photos";
// s016: Photos' own XMP namespace (photos:Develop -- the non-destructive edit).
inline constexpr const char* kNamespace = "https://github.com/scott8420/photos/ns/1.0/";

std::string sidecar_path(const std::string& photo_path);   // photo + ".xmp"

// The XMP packet for these values (always carries kCreator).
std::string to_xmp(const PhotoMeta& m);
// Was this packet written by Photos?
bool is_ours(std::string_view text);
// Read the fields a packet has into `m` (fields it lacks are left alone).
// Returns false if it does not look like XMP at all.
bool parse_into(std::string_view text, PhotoMeta& m);

// At scan time: find the photo's sidecar ("x.jpg.xmp", else "x.xmp"), note it
// in p.exif.sidecar / sidecar_ours, and apply what it says to p.
void read_sidecar_into(Photo& p);

// Keeps the sidecars in step with the library, writing only what changed.
class SidecarSync {
public:
    enum class Result { Written, Unchanged, Foreign, NoPhotoFile, Failed };
    struct Done { std::string id; Result result; };

    // What each photo's sidecar says now: what the scan read (the originals).
    void reset(const Library& lib);
    // Write every photo whose values differ from what its sidecar says.
    std::vector<Done> sync(const Library& lib);

private:
    std::map<std::string, PhotoMeta> m_on_disk;   // by photo id
};

const char* result_name(SidecarSync::Result r);

}  // namespace photos::model::xmp
