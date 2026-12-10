#pragma once
// model::files -- s013. Moving and renaming photo files. GTK-free.
//
// A MOVE is "this file goes to that path" -- a rename is a move inside its
// own folder. plan_* work out the paths (names kept unique, extensions kept);
// apply() does them, sidecars (.xmp) included, and if one fails it puts back
// the ones already done, so a batch is all or nothing. Undo is apply() of the
// moves reversed.
//
// A photo keeps its id when it moves (ids are stable within a run); the
// Library updates its path, folder and name (Library::relocate) and albums
// follow the path (Albums::rewrite_paths). Neither is a metadata edit: the
// Shell keeps file steps beside the journals in its one undo order.

#include "model/Library.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model::files {

struct Move {
    std::string from, to;
    bool operator==(const Move&) const = default;
};

// "" when fine; otherwise why not ("A name can't contain /").
std::string bad_name(std::string_view name);

// "IMG_1.jpg" -> {"IMG_1", ".jpg"}  ("archive.tar.gz" -> {"archive.tar", ".gz"}; ".hidden" -> {".hidden", ""}).
std::pair<std::string, std::string> split_ext(std::string_view name);

// A pattern for batch rename. Tokens:
//   {name}   the old name without its extension    {n}  1, 2, 3 ... (start)
//   {nn} {nnn}  the same, zero padded               {date} 2026-08-14   {time} 10-22
//   {folder}    the folder's name
// The extension is always the photo's own. "" pattern = keep the old names.
std::string expand(std::string_view pattern, const Photo& p, int n);

// Plan renames in place. `names` are the new FILE names (extension included).
// A name that is taken (on disk, or earlier in the batch) gets " (2)", " (3)".
// `exists` answers "is there a file at this path?" (the disk; tests fake it).
using Exists = std::function<bool(const std::string&)>;
std::vector<Move> plan_renames(const std::vector<const Photo*>& photos, const std::vector<std::string>& names,
                               const Exists& exists);
// Plan moving into `folder` (same names; taken ones get " (2)").
std::vector<Move> plan_move(const std::vector<const Photo*>& photos, const std::string& folder, const Exists& exists);

// Do them (each photo, then its sidecar if there is one). On a failure every
// move already made is undone and `why` says what failed. True = all done.
bool apply(const std::vector<Move>& moves, std::string* why = nullptr);
// The moves that undo these.
std::vector<Move> reversed(const std::vector<Move>& moves);

// A disk-backed Exists.
bool on_disk(const std::string& path);

}  // namespace photos::model::files
