#pragma once
// model::Albums -- s012. Albums: named sets of photos, kept by Photos.
// GTK-free.
//
// An album holds photo PATHS, not ids or copies: the files stay where they
// are (an album is not a folder), and a path survives a rescan. A photo can
// be in any number of albums. A path whose file has gone is kept (it may
// come back: an unplugged disk, an undone trash) and simply shows nothing.
//
// Every change is a verb through the album journal (RULES: undo from the
// first write) -- this is the store: Id = album id ("album-3"), Value =
// Album (name, its place in the list, the paths). Creating is a put from
// nothing, deleting a put of nothing, so both undo like any edit.
//
// Kept in ~/.local/share/photos/albums.json (save / load, atomic).

#include "model/Undo.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model {

struct Album {
    std::string name;
    int order = 0;                    // its place in the sidebar (creation order)
    std::vector<std::string> paths;   // sorted, unique
    bool operator==(const Album&) const = default;
};

class Albums {
public:
    using Id    = std::string;
    using Value = Album;

    // ── the journal's contract ──────────────────────────────────────────────
    std::optional<Album> get(const Id& id) const;
    void put(const Id& id, const std::optional<Album>& v);

    // ── the one-door guard (as Library) ─────────────────────────────────────
    void set_door(std::function<bool()> open) { m_door = std::move(open); }
    int  strays() const { return m_strays; }
    void set_on_change(std::function<void()> f) { m_changed = std::move(f); }

    // s013 -- files moved: every album follows them. Not a user choice on
    // the albums (the file step is the step), so not through the door.
    // Returns how many paths changed.
    int rewrite_paths(const std::vector<std::pair<std::string, std::string>>& from_to);

    // In sidebar order.
    std::vector<std::pair<Id, Album>> list() const;
    const Album* find(const Id& id) const;
    bool empty() const { return m_albums.empty(); }
    Id   new_id();             // never handed out before (persisted)
    int  next_order() const;   // after the last

    // ── keeping them ────────────────────────────────────────────────────────
    std::string to_json() const;
    bool        from_json(const std::string& json);   // false = left as it was
    bool        save(const std::string& path) const;  // atomic: tmp + rename
    bool        load(const std::string& path);        // not a step

private:
    std::vector<std::pair<Id, Album>> m_albums;   // by id
    int m_next = 1;
    int m_strays = 0;
    std::function<bool()> m_door;
    std::function<void()> m_changed;
};

using AlbumJournal = Journal<Albums>;

namespace album {

using Paths = std::vector<std::string>;

// "Trip" -> "Trip"; taken -> "Trip 2", "Trip 3"... ("" -> "New album").
std::string unique_name(const Albums& a, std::string_view wanted, const std::string& except_id = {});

// ── the verbs. Each is ONE step; each returns false for a no-op. ───────────
// Create: returns the new id ("" = nothing made). `paths` may be empty.
std::string create(AlbumJournal& j, Albums& a, std::string_view name, const Paths& paths = {});
bool rename(AlbumJournal& j, Albums& a, const std::string& id, std::string_view name);
bool remove(AlbumJournal& j, Albums& a, const std::string& id);          // the album, not the photos
bool add(AlbumJournal& j, Albums& a, const std::string& id, const Paths& paths);
bool take_out(AlbumJournal& j, Albums& a, const std::string& id, const Paths& paths);

// The verb table the selftest gate walks (one door, undo, redo).
struct Verb {
    std::string name;
    std::function<bool(AlbumJournal&, Albums&, const std::string& id)> run;
};
const std::vector<Verb>& verbs();

}  // namespace album
}  // namespace photos::model
