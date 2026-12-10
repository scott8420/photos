#pragma once
// model/Metadata -- s002. The metadata drawer's model: what to show for the
// selected photo(s), and every edit it can make. GTK-free.
//
// Every edit is a VERB that goes through the journal (RULES: undo from the
// first write) -- the Library is the store, PhotoMeta the value. A verb takes
// the SELECTION (one id or many) and writes the same change to each, as ONE
// step: "Rate 3 photos" is one Ctrl+Z.
//
// Multi-select reads through summarize(): a field every selected photo agrees
// on shows its value; a field they disagree on is `mixed` (the drawer says
// "Multiple values" and typing sets them all). Tags are counted per tag, so
// the drawer can show which are on all and which on some.
//
// Edits are kept in an app-side file (save_edits / load_edits, JSON keyed by
// the photo's path), not written into the photos themselves -- yet. Whether
// they also go into the files (XMP sidecars / EXIF) is Scott's call; see
// ARCHITECTURE "Open architectural decisions".

#include "model/Library.hpp"
#include "model/Undo.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace photos::model {

using PhotoJournal = Journal<Library>;

namespace meta {

using Ids = std::vector<std::string>;

// The editable text fields, in the order the drawer shows them.
enum class Field { Title, Description, Taken, Place, Author, Copyright };   // s005: Copyright
const char* field_name(Field f);   // "title", "description", ...

// ── what the drawer shows ───────────────────────────────────────────────────
struct Shown {
    std::string value;     // the shared value ("" when mixed)
    bool        mixed = false;
};
struct TagCount {
    std::string tag;
    int         count = 0;   // how many of the selection carry it
};
struct Summary {
    int  count = 0;                        // photos summarised (0 = nothing selected)
    std::string heading;                   // "IMG_2040.jpg" / "3 photos"
    std::string subheading;                // "Aug 14, 2026 · Iceland 2026" / "Aug 2 - Nov 23, 2026"
    Shown title, description, taken, place, author, copyright;
    int  rating = 0;                       // shared rating (0 when mixed)
    bool rating_mixed = false;
    std::vector<TagCount> tags;            // sorted by tag
    // Read-only facts, label -> value, in order. s005: in two groups --
    // `facts` the file and its pixels (size, depth, colour), `camera` what
    // the camera wrote (exposure, flash, GPS...). Empty rows are left out.
    std::vector<std::pair<std::string, std::string>> facts;
    std::vector<std::pair<std::string, std::string>> camera;

    const Shown& field(Field f) const;
};
Summary summarize(const Library& lib, const Ids& ids);

// ── rules the verbs and the drawer share ───────────────────────────────────
// "YYYY-MM-DD HH:MM" with a real month / day / hour / minute.
bool valid_taken(std::string_view s);
// Trimmed, inner whitespace squeezed to one space, lowercased. "" = refused.
std::string normalize_tag(std::string_view s);
// "a, b ,, c" -> {"a","b","c"} (normalized, unique, in order given).
std::vector<std::string> split_tags(std::string_view s);
// "3.4 MB", "820 KB".
std::string human_bytes(long long bytes);
// s005: "8 bits per channel  ·  24-bit RGB" ("" when unknown).
std::string depth_text(const Exif& x);
// s005: "63.4186° N, 19.0060° W  ·  12 m".
std::string gps_text(const Exif& x);

// ── the verbs: every edit the drawer offers. Each is ONE step. ─────────────
// Each returns true if anything changed (a no-op is not a step).
// s009: a rating is -1..5; kRejected (-1) is a reject, as in XMP (xmp:Rating
// -1 = "rejected" -- darktable and Lightroom read it so too).
inline constexpr int kRejected = -1;
bool set_field(PhotoJournal& j, Library& lib, const Ids& ids, Field f, const std::string& value);
bool set_rating(PhotoJournal& j, Library& lib, const Ids& ids, int rating);
bool add_tags(PhotoJournal& j, Library& lib, const Ids& ids, const std::vector<std::string>& tags);
bool remove_tag(PhotoJournal& j, Library& lib, const Ids& ids, const std::string& tag);
// s016 -- the non-destructive edit. set_develop: the editor's Done (one
// photo, the whole edit, one step). rotate: quarter turns on each photo's
// own edit (the grid's Rotate left / right). reset_develop: the original.
bool set_develop(PhotoJournal& j, Library& lib, const Ids& ids, const develop::Develop& d);
bool rotate(PhotoJournal& j, Library& lib, const Ids& ids, int quarter_turns);
bool reset_develop(PhotoJournal& j, Library& lib, const Ids& ids);
// s017 -- cull: keep one (it is picked: 1 star if it had none, a reject
// taken back) and reject the others, as ONE step.
bool keep_only(PhotoJournal& j, Library& lib, const std::string& keep, const Ids& others);
// Put the photos back the way the source had them (every field).
bool revert(PhotoJournal& j, Library& lib, const Ids& ids);

// The verb table, walked by the selftest gate (one door, undo, redo). A verb
// the drawer offers and this lacks is the gap the gate cannot see -- add it
// here in the same change that adds the control.
struct Verb {
    std::string name;
    std::function<bool(PhotoJournal&, Library&, const Ids&)> run;
};
const std::vector<Verb>& verbs();

// ── keeping edits between runs ─────────────────────────────────────────────
// Every photo whose metadata differs from what the source said, as JSON keyed
// by path. Loading applies them under Library::Loading (not a user choice) and
// returns how many photos it changed; a bad file changes nothing.
std::string edits_json(const Library& lib);
int         apply_edits_json(Library& lib, const std::string& json);
bool        save_edits(const Library& lib, const std::string& path);   // atomic: tmp + rename
int         load_edits(Library& lib, const std::string& path);

}  // namespace meta
}  // namespace photos::model
