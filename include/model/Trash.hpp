#pragma once
// model::trash -- s011. Getting a photo back OUT of the desktop Trash.
// GTK-free (std::filesystem), so the selftest drives it on a fake Trash.
//
// Putting a file IN the Trash is the UI's job (Gio::File::trash, which
// follows the freedesktop.org Trash spec and is what Files does). Taking it
// back is not in Gio without gvfs, so this reads the spec's own layout:
//
//   <trash>/files/<name>            the file
//   <trash>/info/<name>.trashinfo   [Trash Info] Path=<url-escaped> DeletionDate=...
//
// The home Trash ($XDG_DATA_HOME/Trash) keeps absolute paths; a Trash at the
// top of another volume ($topdir/.Trash-$uid or $topdir/.Trash/$uid) keeps
// paths relative to that top. A file trashed twice from one place: the
// newest wins (DeletionDate sorts as text, ISO 8601).

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model::trash {

struct Dir {
    std::string dir;      // the Trash directory (holds files/ and info/)
    std::string topdir;   // "" for the home Trash (absolute paths)
};

struct Info {
    std::string path;      // decoded; absolute, or relative to the topdir
    std::string deleted;   // "2026-12-09T23:40:12"
};
std::optional<Info> parse_info(std::string_view text);
std::string url_decode(std::string_view s);

struct Trashed {
    std::string original;  // where it came from
    std::string file;      // where it is now
    std::string info;      // its .trashinfo
    std::string deleted;
};
// Where the file trashed from `original` is now (the newest such), if any.
std::optional<Trashed> find(const std::string& original, const std::vector<Dir>& dirs);

// The Trash directories a file at `path` could have gone to: the home Trash
// first, then those at the top of `path`'s volume (when that is not home's).
std::vector<Dir> dirs_for(const std::string& path, const std::string& home_trash, unsigned uid);

// Move it back and drop its .trashinfo. Refuses (false, `why`) when something
// already sits at the original path, or its folder has gone.
bool restore(const Trashed& t, std::string* why = nullptr);

}  // namespace photos::model::trash
