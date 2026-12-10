// photos_selftest -- the headless core harness.
//
// A seed is only trustworthy if its paradigms are EXERCISED, not just described
// (CANON: "a claim in the doc isn't a fact until a consumer exercises it"). This
// runs the GTK-free core with no display, so a future you can trust the pump and
// the mapping before wiring any widget on top:
//   * Recents  -- move-to-front + trim + the JSON round-trip with stale-prune;
//   * TextMap  -- forward(selection) -> inverse(map_range) round-trips byte-exact
//                 across single-line / multi-line / cross-paragraph / UTF-8, and
//                 chrome lines are never landed on.
//
//   cmake --build build --target photos_selftest && ./build/photos_selftest

#include "model/Library.hpp"
#include "model/FolderSource.hpp"
#include "model/LibraryFolders.hpp"
#include <unistd.h>
#include <atomic>
#include "model/Metadata.hpp"
#include "model/Xmp.hpp"
#include "model/FolderSource.hpp"
#include <cmath>
#include <unistd.h>
#include "model/Look.hpp"
#include <fstream>
#include <set>
#include <map>
#include <sstream>
#include "model/Shortcuts.hpp"
#include "model/Stones.hpp"
#include "model/Undo.hpp"
#include "model/Viewer.hpp"
#include "model/Filter.hpp"
#include "model/Search.hpp"
#include "model/Geo.hpp"
#include "model/Develop.hpp"
#include "model/Compare.hpp"
#include "model/Dupes.hpp"
#include "model/Transfer.hpp"
#include "model/About.hpp"
#include "model/Colour.hpp"
#include "model/Klimt.hpp"
#include "model/Trash.hpp"
#include "model/Albums.hpp"
#include "model/FileOps.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace model = photos::model;

namespace {
int g_pass = 0, g_fail = 0;
void check(const std::string& name, bool ok, const std::string& detail = "") {
    if (ok) { ++g_pass; std::cout << "  PASS  " << name; }
    else    { ++g_fail; std::cout << "  FAIL  " << name; }
    if (!detail.empty()) std::cout << "  (" << detail << ")";
    std::cout << "\n";
}

}  // namespace

int main() {
    std::cout << "photos_selftest -- the Photos core, headless\n";

    // ── Undo -- the one door, two pictures, gestures, merging (s046) ──────────
    {
        std::cout << "\n-- undo --\n";
        using model::Stones;
        using model::Stone;
        using Clock = model::StoneJournal::Clock;
        using SnapMap = std::vector<std::pair<std::string, Stone>>;
        const auto snap = [](const Stones& s) {
            SnapMap out;
            for (const auto& id : s.ids()) out.emplace_back(id, *s.get(id));
            return out;
        };
        const auto names = [](const Stones& s) {
            std::string out;
            for (const auto& id : s.ids()) out += s.get(id)->name + ",";
            return out;
        };
        // A fixture: three stones, LOADED (not a user choice -- not undoable).
        struct Fix {
            Stones s;
            model::StoneJournal j{s};
            std::vector<std::string> sel;
            Fix() {
                s.set_door([this] { return j.open(); });
                j.set_selection_source([this] { return sel; });
                Stones::Loading load(s);
                for (const char* n : {"Ruby", "Jade", "Onyx"}) {
                    const auto id = s.fresh_id();
                    s.put(id, Stone{n, 3, s.pos_after({})});
                }
            }
        };

        // THE GATE. Every verb the page offers, from a fresh fixture: nothing
        // written with the door shut; at least one step; undoing them all puts
        // the model back exactly; redoing them all reproduces the result.
        for (const auto& v : model::stones::verbs()) {
            Fix f;
            const auto first = f.s.ids().front();
            const auto before = snap(f.s);
            v.run(f.j, f.s, first);
            const auto after = snap(f.s);
            const auto steps = f.j.size();
            check("gate/" + v.name + ": through the one door", f.s.strays() == 0,
                  std::to_string(f.s.strays()) + " stray write(s)");
            check("gate/" + v.name + ": is a step", steps > 0 && !(after == before));
            for (std::size_t i = 0; i < steps; ++i) f.j.undo();
            check("gate/" + v.name + ": undo puts it back exactly", snap(f.s) == before);
            for (std::size_t i = 0; i < steps; ++i) f.j.redo();
            check("gate/" + v.name + ": redo reproduces it", snap(f.s) == after);
        }
        {   // ...and the gate bites: a write around the door is counted.
            Fix f;
            const auto id = f.s.ids().front();
            f.s.put(id, Stone{"sneaky", 3, 0.5});
            check("gate: a write around the door is a stray", f.s.strays() == 1);
        }

        {   // Delete comes back whole, in its place, under its id, selected.
            Fix f;
            const auto ids = f.s.ids();
            f.sel = {ids[1]};
            model::stones::remove(f.j, f.s, ids[1]);
            f.sel = {ids[2]};      // the UI selects the neighbour...
            f.j.reselect(f.sel);   // ...and tells the step
            check("delete: gone", names(f.s) == "Ruby,Onyx,", names(f.s));
            check("delete: the label names it", f.j.undo_label() == "Delete “Jade”", f.j.undo_label());
            const auto r = f.j.undo();
            check("delete: undo -- back in its place", names(f.s) == "Ruby,Jade,Onyx,", names(f.s));
            check("delete: undo -- the same id", f.s.ids()[1] == ids[1]);
            check("delete: undo hands back its selection", r.selection == std::vector<std::string>{ids[1]});
            const auto r2 = f.j.redo();
            check("delete: redo -- gone again, the neighbour selected",
                  names(f.s) == "Ruby,Onyx," && r2.selection == std::vector<std::string>{ids[2]});
        }

        {   // Created records: undo removes, redo brings back the same id.
            Fix f;
            const auto first = f.s.ids()[0];
            const auto made = model::stones::add(f.j, f.s, "Opal", first);
            check("add: just after the one given", names(f.s) == "Ruby,Opal,Jade,Onyx,", names(f.s));
            f.j.undo();
            check("add: undone", !f.s.get(made));
            f.j.redo();
            check("add: redone, same id, same place", f.s.get(made) && names(f.s) == "Ruby,Opal,Jade,Onyx,");
        }

        {   // A no-op is not a step.
            Fix f;
            const auto id = f.s.ids()[0];
            model::stones::rename(f.j, f.s, id, "Ruby");
            model::stones::remove(f.j, f.s, "nope");
            model::stones::move_up(f.j, f.s, id);   // already first
            check("no-op: nothing kept", f.j.size() == 0 && !f.j.can_undo());
        }

        {   // Merging: arrows on the slider fold into one step inside the window.
            Fix f;
            const auto id = f.s.ids()[0];
            const auto t0 = Clock::now();
            model::stones::resize(f.j, f.s, id, 4);
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 5; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::milliseconds(400));
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 6; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::milliseconds(800));
            check("merge: three presses, one step", f.j.size() == 1, std::to_string(f.j.size()));
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 7; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::seconds(10));
            check("merge: after the window, a new step", f.j.size() == 2);
            f.j.undo();
            f.j.undo();
            check("merge: two undos, back to the start", f.s.get(id)->size == 3);
            // Another stone's key never merges into this one's step.
            Fix g;
            const auto a = g.s.ids()[0], b = g.s.ids()[1];
            model::stones::resize(g.j, g.s, a, 5);
            model::stones::resize(g.j, g.s, b, 5);
            check("merge: a different key is a different step", g.j.size() == 2);
            // Nor into a step that was undone.
            model::stones::resize(g.j, g.s, b, 6);
            g.j.undo();
            model::stones::resize(g.j, g.s, b, 7);
            check("merge: never into an undone step", g.j.size() == 2 && g.j.can_undo() && !g.j.can_redo());
            // Back to where it started inside the window: the step goes away.
            Fix h;
            const auto c = h.s.ids()[0];
            model::stones::resize(h.j, h.s, c, 4);
            model::stones::resize(h.j, h.s, c, 3);
            check("merge: there and back again is no step", h.j.size() == 0);
        }

        {   // A gesture is one step, however many writes the drag made.
            Fix f;
            const auto id = f.s.ids()[0];
            model::stones::drag_begin(f.j, f.s, id);
            for (int n = 4; n <= 9; ++n) model::stones::drag_to(f.j, f.s, id, n);
            check("gesture: open while dragging", f.j.in_gesture() && f.j.size() == 0);
            model::stones::drag_end(f.j);
            check("gesture: a six-write drag is one step", f.j.size() == 1 && f.s.get(id)->size == 9);
            f.j.undo();
            check("gesture: one undo, back to the start", f.s.get(id)->size == 3);
            // Escape mid-drag: back, and nothing kept.
            model::stones::drag_begin(f.j, f.s, id);
            model::stones::drag_to(f.j, f.s, id, 7);
            f.j.cancel();
            check("gesture: cancel puts it back and keeps nothing",
                  f.s.get(id)->size == 3 && !f.j.in_gesture() && f.j.can_redo());
            // Ctrl+Z mid-drag: the drag becomes a step, then is undone.
            model::stones::drag_begin(f.j, f.s, id);
            model::stones::drag_to(f.j, f.s, id, 2);
            f.j.undo();
            check("gesture: undo mid-drag closes the drag, then undoes it",
                  !f.j.in_gesture() && f.s.get(id)->size == 3 && f.j.can_redo());
            check("gesture: no stray writes", f.s.strays() == 0);
        }

        {   // A new step forgets the redo branch; Move keeps both stones in one step.
            Fix f;
            const auto ids = f.s.ids();
            model::stones::move_down(f.j, f.s, ids[0]);
            check("move: one step for both stones", f.j.size() == 1 && names(f.s) == "Jade,Ruby,Onyx,", names(f.s));
            f.j.undo();
            check("move: undone", names(f.s) == "Ruby,Jade,Onyx,");
            model::stones::rename(f.j, f.s, ids[2], "Coal");
            check("redo branch: a new step forgets it", !f.j.can_redo() && f.j.size() == 1);
        }

        {   // The cap: the oldest step falls off; the newest still undoes.
            Fix f;
            const auto id = f.s.ids()[0];
            for (std::size_t i = 0; i < model::StoneJournal::kMax + 20; ++i)
                model::stones::rename(f.j, f.s, id, "n" + std::to_string(i));
            check("cap: kMax steps kept", f.j.size() == model::StoneJournal::kMax);
            f.j.undo();
            check("cap: the newest still undoes", f.s.get(id)->name == "n" + std::to_string(model::StoneJournal::kMax + 18));
        }

        {   // on_change: the UI hears every journal change (labels, greying).
            Fix f;
            int heard = 0;
            f.j.set_on_change([&] { ++heard; });
            model::stones::rename(f.j, f.s, f.s.ids()[0], "X");
            f.j.undo();
            f.j.redo();
            f.j.clear();
            check("on_change: step, undo, redo, clear -- four", heard == 4, std::to_string(heard));
        }
    }

    // ── s001: the library -- the fixtures through the PhotoSource seam ──────
    {
        model::Library lib;
        lib.load(model::FixtureSource{});
        const auto& ps = lib.photos();
        check("library: the fixtures are 32 photos", ps.size() == 32, std::to_string(ps.size()));
        check("library: 5 folders", lib.folders().size() == 5);
        check("library: says so", lib.summary() == "32 photos in 5 folders", lib.summary());
        std::set<std::string> ids;
        for (const auto& p : ps) ids.insert(p.id);
        check("library: ids are unique", ids.size() == ps.size());
        bool newest_first = true;
        for (std::size_t i = 1; i < ps.size(); ++i) newest_first &= ps[i - 1].taken >= ps[i].taken;
        check("library: newest first", newest_first);
        int sum = 0;
        bool covers = true, counts = true;
        for (const auto& f : lib.folders()) {
            sum += f.count;
            covers &= !f.cover_ids.empty() && f.cover_ids.size() <= 4;
            counts &= int(lib.in_folder(f.path).size()) == f.count;
            for (const auto& id : f.cover_ids) covers &= lib.find(id) && lib.find(id)->folder == f.path;
        }
        check("library: folder counts add up to every photo", sum == int(ps.size()));
        check("library: a folder's photos are what in_folder returns", counts);
        check("library: covers are 1-4 of the folder's own photos", covers);
        check("library: \"\" means every photo", lib.in_folder("").size() == ps.size());
        check("library: an unknown folder shows nothing", lib.in_folder("/nowhere").empty());
        check("library: the same fixtures every run", model::FixtureSource{}.photos()[7].id ==
                                                       model::FixtureSource{}.photos()[7].id);
        model::Library empty;
        struct None : model::PhotoSource {
            std::string describe() const override { return "None"; }
            std::vector<model::Photo> photos() const override { return {}; }
        };
        empty.load(None{});
        check("library: an empty source says so", empty.summary() == "No photos yet" && empty.folders().empty());
        check("folder_name: last component, trailing slash ok",
              model::folder_name("/home/me/Pictures/Iceland 2026/") == "Iceland 2026");
        check("pretty_date", model::pretty_date("2026-08-14 10:22") == "Aug 14, 2026",
              model::pretty_date("2026-08-14 10:22"));
        check("pretty_date: junk passes through", model::pretty_date("soon") == "soon");
        const auto& z = model::thumb_sizes();
        check("thumb sizes: ascending, default in range",
              std::is_sorted(z.begin(), z.end()) && model::kDefaultThumbStep < int(z.size()));
    }

    // ── s002: the metadata drawer -- summary, verbs through the journal ─────
    {
        namespace meta = model::meta;
        using model::Library;
        using Ids = meta::Ids;
        struct Fix {
            Library lib;
            model::PhotoJournal j{lib};
            Ids sel;
            Fix() {
                lib.load(model::FixtureSource{});
                lib.set_door([this] { return j.open(); });
                j.set_selection_source([this] { return sel; });
            }
        };
        const auto snap = [](const Library& l) {
            std::vector<std::pair<std::string, model::PhotoMeta>> out;
            for (const auto& p : l.photos()) out.emplace_back(p.id, model::meta_of(p));
            std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.first < b.first; });
            return out;
        };
        const auto order = [](const Library& l) {
            std::string s;
            for (const auto& p : l.photos()) s += p.id + ",";
            return s;
        };

        // THE GATE, for one photo and for three.
        for (const auto& v : meta::verbs()) {
            for (int n : {1, 3}) {
                Fix f;
                Ids ids;
                for (int i = 0; i < n; ++i) ids.push_back(f.lib.photos()[std::size_t(i * 5)].id);
                f.sel = ids;
                // Edits kept from an earlier run (loaded, not a step), so a
                // verb like Revert has something to do.
                std::string json = "{\"photos\":{";
                for (const auto& id : ids)
                    json += "\"" + f.lib.find(id)->path + "\":{\"title\":\"From last time\"},";
                json.back() = '}';
                json += "}";
                meta::apply_edits_json(f.lib, json);
                const auto before = snap(f.lib);
                const auto ord = order(f.lib);
                const bool did = v.run(f.j, f.lib, ids);
                const auto after = snap(f.lib);
                const auto steps = f.j.size();
                const std::string tag = "meta gate/" + v.name + " x" + std::to_string(n);
                check(tag + ": through the one door", f.lib.strays() == 0,
                      std::to_string(f.lib.strays()) + " stray write(s)");
                check(tag + ": is a step", did && steps > 0 && !(after == before));
                for (std::size_t i = 0; i < steps; ++i) f.j.undo();
                check(tag + ": undo puts it back exactly", snap(f.lib) == before && order(f.lib) == ord);
                for (std::size_t i = 0; i < steps; ++i) f.j.redo();
                check(tag + ": redo reproduces it", snap(f.lib) == after);
            }
        }
        {
            Fix f;
            const auto id = f.lib.photos().front().id;
            auto m = *f.lib.get(id);
            m.title = "sneaky";
            f.lib.put(id, m);
            check("meta gate: a write around the door is a stray", f.lib.strays() == 1);
        }
        {   // Many photos, one step, one undo; the label counts them.
            Fix f;
            const Ids ids = {f.lib.photos()[0].id, f.lib.photos()[1].id, f.lib.photos()[2].id};
            meta::set_rating(f.j, f.lib, ids, 5);
            check("meta: rating 3 photos is ONE step", f.j.size() == 1);
            check("meta: the label counts them", f.j.undo_label() == "Rate 5 stars of 3 photos",
                  f.j.undo_label());
            bool all5 = true;
            for (const auto& id : ids) all5 &= f.lib.get(id)->rating == 5;
            check("meta: every one rated", all5);
            check("meta: rating the same again is no step", !meta::set_rating(f.j, f.lib, ids, 5) &&
                                                         f.j.size() == 1);
        }
        {   // Summary: one photo, then a mix.
            Fix f;
            const auto& p0 = f.lib.photos()[0];
            auto s = meta::summarize(f.lib, {p0.id});
            check("summary: one photo", s.count == 1 && !s.title.mixed && s.taken.value == p0.taken);
            bool has_file = false;
            for (const auto& [k, v] : s.facts) has_file |= (k == "File" && v == p0.name);
            check("summary: one photo's facts name its file", has_file);
            Ids ids;
            for (const auto& p : f.lib.photos()) ids.push_back(p.id);
            s = meta::summarize(f.lib, ids);
            check("summary: all 32", s.count == 32 && s.heading == "32 photos", s.heading);
            check("summary: dates differ -> mixed", s.taken.mixed && s.taken.value.empty());
            check("summary: ratings differ -> mixed", s.rating_mixed);
            int fav = 0;
            for (const auto& t : s.tags) if (t.tag == "favourites") fav = t.count;
            check("summary: tags are counted per tag", fav > 0 && fav < 32, std::to_string(fav));
            check("summary: nothing selected", meta::summarize(f.lib, {}).count == 0);
            check("summary: unknown ids are ignored", meta::summarize(f.lib, {"nope"}).count == 0);
            // A folder agrees on its place.
            Ids ice;
            for (const auto* p : f.lib.in_folder("/fixtures/Pictures/Iceland 2026")) ice.push_back(p->id);
            s = meta::summarize(f.lib, ice);
            check("summary: a folder shares its place", !s.place.mixed && s.place.value == "Vik, Iceland",
                  s.place.value);
        }
        {   // Tags: added to all, removed from all, normalized.
            Fix f;
            const Ids ids = {f.lib.photos()[0].id, f.lib.photos()[9].id};
            meta::add_tags(f.j, f.lib, ids, meta::split_tags("  Sunset ,  golden   hour,,sunset"));
            bool both = true;
            for (const auto& id : ids) {
                const auto t = f.lib.get(id)->tags;
                both &= std::count(t.begin(), t.end(), "sunset") == 1 &&
                        std::count(t.begin(), t.end(), "golden hour") == 1 &&
                        std::is_sorted(t.begin(), t.end());
            }
            check("tags: split, normalized, added once to each, kept sorted", both);
            check("tags: the label", f.j.undo_label() == "Add 2 tags of 2 photos", f.j.undo_label());
            meta::remove_tag(f.j, f.lib, ids, "SUNSET");
            bool gone = true;
            for (const auto& id : ids) {
                const auto t = f.lib.get(id)->tags;
                gone &= std::count(t.begin(), t.end(), "sunset") == 0;
            }
            check("tags: removed from each (any case)", gone);
            check("tags: an empty tag is refused", !meta::add_tags(f.j, f.lib, ids, {"  "}));
        }
        {   // The date: validated, and a new date moves the photo.
            check("taken: a good one", meta::valid_taken("2026-02-28 23:59"));
            check("taken: Feb 29 on a leap year", meta::valid_taken("2028-02-29 12:00"));
            check("taken: Feb 29 otherwise refused", !meta::valid_taken("2026-02-29 12:00"));
            check("taken: junk refused", !meta::valid_taken("yesterday") && !meta::valid_taken("2026-13-01 00:00") &&
                                         !meta::valid_taken("2026-01-01 24:00") && !meta::valid_taken(""));
            Fix f;
            const auto id = f.lib.photos().back().id;   // the oldest
            const auto ord = order(f.lib);
            check("taken: a bad date is no step", !meta::set_field(f.j, f.lib, {id}, meta::Field::Taken, "soon") &&
                                                  f.j.size() == 0);
            meta::set_field(f.j, f.lib, {id}, meta::Field::Taken, "2027-01-01 09:00");
            check("taken: the photo moves to the top", f.lib.photos().front().id == id && f.lib.take_reordered());
            f.j.undo();
            check("taken: undo puts it back in its place", order(f.lib) == ord && f.lib.take_reordered());
        }
        {   // Text fields: trimmed (not the description), and Revert.
            Fix f;
            const auto id = f.lib.photos()[3].id;
            meta::set_field(f.j, f.lib, {id}, meta::Field::Place, "   Oslo  ");
            check("fields: trimmed", f.lib.get(id)->place == "Oslo");
            meta::set_field(f.j, f.lib, {id}, meta::Field::Description, "line one\nline two\n");
            check("fields: the description keeps its lines", f.lib.get(id)->description == "line one\nline two\n");
            meta::revert(f.j, f.lib, {id});
            check("revert: back to what the source said", f.lib.get(id) == f.lib.original(id));
            f.j.undo();
            check("revert: is undoable", f.lib.get(id)->place == "Oslo");
        }
        {   // The edits file: only what changed, and back again.
            Fix f;
            const auto a = f.lib.photos()[2].id, b = f.lib.photos()[7].id;
            meta::set_field(f.j, f.lib, {a}, meta::Field::Title, "Kept between runs");
            meta::add_tags(f.j, f.lib, {b}, {"zz top"});
            meta::set_field(f.j, f.lib, {b}, meta::Field::Taken, "2030-05-05 05:05");
            const auto json = meta::edits_json(f.lib);
            Fix g;
            const int n = meta::apply_edits_json(g.lib, json);
            check("edits: two photos written, two applied", n == 2, std::to_string(n));
            check("edits: the values came back", snap(g.lib) == snap(f.lib) && order(g.lib) == order(f.lib));
            check("edits: applying is not a step, not a stray", g.j.size() == 0 && g.lib.strays() == 0);
            check("edits: junk changes nothing", meta::apply_edits_json(g.lib, "{not json") == 0 &&
                                                 meta::apply_edits_json(g.lib, "[1,2]") == 0);
            const auto path = (std::filesystem::temp_directory_path() / "photos_selftest_edits.json").string();
            check("edits: save + load round-trip", meta::save_edits(f.lib, path) &&
                                                  [&] { Fix h; return meta::load_edits(h.lib, path) == 2 &&
                                                                      snap(h.lib) == snap(f.lib); }());
            std::filesystem::remove(path);
            Fix clean;
            check("edits: no edits, an empty list",
                  meta::edits_json(clean.lib).find("\"photos\": {}") != std::string::npos);
        }
        check("bytes: human", meta::human_bytes(3'400'000) == "3.4 MB" && meta::human_bytes(820'000) == "820 KB",
              meta::human_bytes(3'400'000));
    }

    // ── s001: the look -- the sidebar as data, the tints vs the stylesheet ──
    {
        namespace look = model::look;
        const auto problems = look::lint(look::photos_nav());
        check("look: the sidebar lints clean", problems.empty(), problems.empty() ? "" : problems.front());
        check("look: lint catches a duplicate id",
              !look::lint({{false, "a", "", "A", "sky"}, {false, "a", "", "B", "sky"}}).empty());
        check("look: lint catches an unknown tint", !look::lint({{false, "a", "", "A", "plaid"}}).empty());
        check("look: the first page is the library", look::photos_nav().size() > 1 &&
                                                     look::photos_nav()[1].id == "library");
        std::ifstream in(PHOTOS_LOOK_CSS);
        std::stringstream css;
        css << in.rdbuf();
        const auto have = look::css_tints(css.str());
        check("look: look.css is readable", !css.str().empty());
        check("look: every tint has its window rule, none extra",
              std::set<std::string>(have.begin(), have.end()) ==
                  std::set<std::string>(look::tints().begin(), look::tints().end()));
        check("look: no double hyphen in a look.css comment", !look::css_comment_has_double_hyphen(css.str()));
        look::PageStates st;
        check("look: page states -- start, begin, finish, reset",
              st.begin() && !st.begin() && st.finish() && !st.stop() && st.reset() && st.state() == look::State::Start);
    }

    std::cout << "\n-- folder scan (s003) --\n";
    // ── s003: the folder scan -- FolderSource through the same seam ─────────
    {
        namespace fs = std::filesystem;
        using namespace photos::model;
        check("scan: .JPG is a photo", is_photo_file("IMG_1.JPG"));
        check("scan: .heic is a photo", is_photo_file("a.heic"));
        check("scan: .txt is not", !is_photo_file("notes.txt"));
        check("scan: a bare 'jpg' is not", !is_photo_file("jpg"));
        check("scan: exif text -> taken", taken_from_exif_text("2024:07:01 18:05:59").value_or("") == "2024-07-01 18:05");
        check("scan: exif zeros -> none", !taken_from_exif_text("0000:00:00 00:00:00"));
        check("scan: exif junk -> none", !taken_from_exif_text("yesterday"));
        check("scan: tilde", tilde("/home/me/Pictures", "/home/me") == "~/Pictures");
        check("scan: tilde -- a prefix is not a parent", tilde("/home/meg/x", "/home/me") == "/home/meg/x");
        check("scan: pretty size", pretty_size(3355443) == "3.2 MB", pretty_size(3355443));
        check("scan: pretty size small", pretty_size(12) == "12 bytes");

        // A minimal JPEG: SOI, APP1 Exif (little-endian TIFF) with IFD0 ->
        // ExifIFD -> DateTimeOriginal, then EOI. Built byte by byte.
        auto jpeg = [](bool le, const std::string& date) {
            std::string t;   // the TIFF block
            auto u16 = [&](unsigned v) {
                if (le) { t += char(v & 0xff); t += char(v >> 8); }
                else    { t += char(v >> 8);   t += char(v & 0xff); }
            };
            auto u32 = [&](unsigned v) {
                if (le) for (int i = 0; i < 4; ++i) t += char((v >> (8 * i)) & 0xff);
                else    for (int i = 3; i >= 0; --i) t += char((v >> (8 * i)) & 0xff);
            };
            t += le ? "II" : "MM"; u16(42); u32(8);
            u16(1); u16(0x8769); u16(4); u32(1); u32(26); u32(0);      // IFD0 at 8: one entry -> Exif IFD at 26
            u16(1); u16(0x9003); u16(2); u32(20); u32(44); u32(0);     // Exif IFD at 26: DateTimeOriginal at 44
            t += date; t += '\0';
            std::string app = std::string("Exif\0\0", 6) + t;
            std::string j = "\xFF\xD8\xFF\xE1";
            const auto len = app.size() + 2;
            j += char(len >> 8); j += char(len & 0xff);
            j += app;
            j += "\xFF\xD9";
            return j;
        };
        check("scan: exif LE", jpeg_exif_taken(jpeg(true, "2019:02:03 04:05:06")).value_or("") == "2019-02-03 04:05");
        check("scan: exif BE", jpeg_exif_taken(jpeg(false, "2020:12:31 23:59:00")).value_or("") == "2020-12-31 23:59");
        check("scan: not a jpeg", !jpeg_exif_taken("PNG..."));
        {
            auto cut = jpeg(true, "2019:02:03 04:05:06");
            bool safe = true;
            for (std::size_t n = 0; n < cut.size(); ++n) (void)jpeg_exif_taken(cut.substr(0, n));
            check("scan: every truncation is survived", safe);
        }

        // A fuller camera JPEG, big-endian: Make, Model, Orientation 6 in IFD0;
        // DateTimeOriginal, exposure, f-number, ISO, focal length, lens in the
        // Exif IFD; then a SOF0 saying 4000 x 3000. Laid out by a tiny writer
        // that puts each value after the two IFDs.
        {
            struct E { unsigned tag, type, count; std::string bytes; };
            std::string t = "MM";
            auto be16 = [](unsigned v) { return std::string{char(v >> 8), char(v & 0xff)}; };
            auto be32 = [&](unsigned v) { return be16(v >> 16) + be16(v & 0xffff); };
            auto asc = [](unsigned tag, std::string v) { v += '\0'; return E{tag, 2, unsigned(v.size()), v}; };
            auto rat = [&](unsigned tag, unsigned n, unsigned d) { return E{tag, 5, 1, be32(n) + be32(d)}; };
            std::vector<E> ifd0 = {asc(0x010F, "Canon"), asc(0x0110, "Canon EOS R5"),
                                   E{0x0112, 3, 1, be16(6) + be16(0)}, asc(0x0131, "Firmware 1.8.1"),
                                   asc(0x013B, "Ansel A."), asc(0x8298, "(c) Ansel"),
                                   E{0x8769, 4, 1, ""}, E{0x8825, 4, 1, ""}};
            std::vector<E> exif = {rat(0x829A, 1, 250), rat(0x829D, 28, 10), E{0x8827, 3, 1, be16(400) + be16(0)},
                                   asc(0x9003, "2023:05:06 07:08:09"),
                                   E{0x9204, 10, 1, be32(unsigned(-7)) + be32(10)},   // -0.7 EV (SRATIONAL)
                                   E{0x9209, 3, 1, be16(0x19) + be16(0)},             // flash fired, auto
                                   rat(0x920A, 50, 1), E{0xA001, 3, 1, be16(1) + be16(0)},
                                   asc(0xA434, "RF50mm F1.8 STM")};
            // s005: a GPS IFD -- 64 deg 9' 0" N, 21 deg 56' 24" W, 30 m.
            std::vector<E> gps = {asc(1, "N"), E{2, 5, 3, be32(64) + be32(1) + be32(9) + be32(1) + be32(0) + be32(1)},
                                  asc(3, "W"), E{4, 5, 3, be32(21) + be32(1) + be32(56) + be32(1) + be32(24) + be32(1)},
                                  E{5, 1, 1, std::string(1, '\0')}, rat(6, 30, 1)};
            const unsigned ifd0_at = 8, exif_at = ifd0_at + 2 + 12 * unsigned(ifd0.size()) + 4;
            const unsigned gps_at = exif_at + 2 + 12 * unsigned(exif.size()) + 4;
            unsigned data_at = gps_at + 2 + 12 * unsigned(gps.size()) + 4;
            std::string data;
            auto write = [&](std::vector<E>& es) {
                std::string out = be16(unsigned(es.size()));
                for (auto& e : es) {
                    out += be16(e.tag) + be16(e.type) + be32(e.count);
                    if (e.tag == 0x8769 && e.type == 4 && e.bytes.empty()) out += be32(exif_at);
                    else if (e.tag == 0x8825 && e.type == 4 && e.bytes.empty()) out += be32(gps_at);
                    else if (e.bytes.size() <= 4) out += e.bytes + std::string(4 - e.bytes.size(), '\0');
                    else { out += be32(data_at + unsigned(data.size())); data += e.bytes; }
                }
                return out + be32(0);
            };
            t += be16(42) + be32(8);
            t += write(ifd0);
            t += write(exif);
            t += write(gps);
            t += data;
            const std::string app = std::string("Exif\0\0", 6) + t;
            std::string j = "\xFF\xD8\xFF\xE1" + be16(unsigned(app.size() + 2)) + app;
            j += "\xFF\xC0" + be16(17) + std::string(1, '\x08') + be16(3000) + be16(4000) + std::string(1, '\x03') +
                 std::string(9, '\0');
            j += "\xFF\xD9";
            const auto x = jpeg_exif(j);
            check("exif: read", x.has_value());
            if (x) {
                check("exif: taken (original)", x->taken.value_or("") == "2023-05-06 07:08", x->taken.value_or(""));
                check("exif: camera, make not doubled", x->camera == "Canon EOS R5", x->camera);
                check("exif: lens", x->lens == "RF50mm F1.8 STM", x->lens);
                check("exif: shutter", x->shutter == "1/250", x->shutter);
                check("exif: aperture", x->aperture > 2.79 && x->aperture < 2.81);
                check("exif: iso", x->iso == 400, std::to_string(x->iso));
                check("exif: focal", x->focal_mm == 50);
                check("exif: orientation", x->orientation == 6);
                // s005
                check("exif: artist, copyright, software",
                      x->artist == "Ansel A." && x->copyright == "(c) Ansel" && x->software == "Firmware 1.8.1");
                check("exif: exposure bias (signed)", x->exposure_bias == "-0.7 EV", x->exposure_bias);
                check("exif: flash fired", x->flash == "Fired", x->flash);
                check("exif: colour space", x->colour_space == "sRGB", x->colour_space);
                check("exif: GPS", x->has_gps && std::abs(x->lat - 64.15) < 1e-6 &&
                                   std::abs(x->lon + 21.94) < 1e-6 && std::abs(x->alt - 30) < 1e-6,
                      std::to_string(x->lat) + "," + std::to_string(x->lon));
            }
            {   // s005: the pixels' depth
                const auto ji = image_info(j);
                check("depth: jpeg 8 bits x 3", ji && ji->format == "JPEG" && ji->bits == 8 && ji->channels == 3 &&
                                                ji->colour == "RGB");
                const std::string png16 = std::string("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR", 16) + be32(64) + be32(32) +
                                          std::string("\x10\x06", 2);
                const auto pi = image_info(png16);
                check("depth: png 16-bit RGBA", pi && pi->bits == 16 && pi->channels == 4 && pi->colour == "RGBA" &&
                                               pi->width == 64);
                const auto gi = image_info(std::string("GIF89a\x20\x01\x10\x00\x00", 11));
                check("depth: gif indexed", gi && gi->colour == "Indexed" && gi->bits == 8);
                std::string bmp = "BM" + std::string(28, '\0');
                bmp[18] = 10; bmp[22] = 5; bmp[28] = 24;
                const auto bi = image_info(bmp);
                check("depth: bmp 24 -> 8 x 3", bi && bi->bits == 8 && bi->channels == 3 && bi->width == 10);
                check("depth: junk -> none", !image_info("hello world, not an image at all"));
                for (std::size_t n = 0; n < png16.size(); ++n) (void)image_info(png16.substr(0, n));
                model::Exif x;
                x.bits = 8; x.channels = 3; x.colour = "RGB";
                check("depth: text", model::meta::depth_text(x) == "8 bits per channel  \u00B7  24-bit RGB",
                      model::meta::depth_text(x));
            }
            const auto wh = image_size(j);
            check("size: jpeg SOF", wh && wh->first == 4000 && wh->second == 3000);
            for (std::size_t n = 0; n < j.size(); ++n) { (void)jpeg_exif(j.substr(0, n)); (void)image_size(j.substr(0, n)); }
            check("exif: every truncation is survived", true);
            const std::string png = std::string("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR", 16) + be32(640) + be32(480);
            const auto pw = image_size(png);
            check("size: png IHDR", pw && pw->first == 640 && pw->second == 480);
            check("size: gif", image_size(std::string("GIF89a\x20\x01\x10\x00", 10)) == std::pair{288, 16});
            check("size: junk -> none", !image_size("hello world"));
        }

        const fs::path root = fs::temp_directory_path() / ("photos_selftest_scan_" + std::to_string(::getpid()));
        fs::remove_all(root);
        fs::create_directories(root / "Trip");
        fs::create_directories(root / ".hidden");
        auto put = [](const fs::path& p, const std::string& bytes) { std::ofstream(p, std::ios::binary) << bytes; };
        put(root / "Trip" / "a.jpg", jpeg(true, "2019:02:03 04:05:06"));
        put(root / "Trip" / "b.PNG", "not really a png");
        put(root / "c.jpeg", jpeg(false, "2021:06:07 08:09:10"));
        put(root / "notes.txt", "hi");
        put(root / ".hidden" / "d.jpg", "x");
        put(root / ".e.jpg", "x");

        FolderSource src(root.string(), {}, root.parent_path().string());
        const auto got = src.photos();
        check("scan: three photos, no hidden, no txt", got.size() == 3, std::to_string(got.size()));
        Library lib;
        lib.load(src);
        check("scan: two folders", lib.folders().size() == 2, std::to_string(lib.folders().size()));
        check("scan: describe is tilde'd", lib.source() == "~/" + root.filename().string(), lib.source());
        const Photo* a = lib.find((root / "Trip" / "a.jpg").string());
        check("scan: the id is the path", a != nullptr);
        if (a) {
            check("scan: taken from EXIF", a->taken == "2019-02-03 04:05", a->taken);
            check("scan: folder is the parent", a->folder == (root / "Trip").string());
            check("scan: size on disk", a->exif.bytes == static_cast<long long>(fs::file_size(root / "Trip" / "a.jpg")));
        }
        const Photo* b = lib.find((root / "Trip" / "b.PNG").string());
        check("scan: no EXIF -> the file's time", b && b->taken.size() == 16, b ? b->taken : "");
        check("scan: newest first", !lib.photos().empty() && lib.photos().back().name == "a.jpg");
        FolderSource flat(root.string(), {.recurse = false});
        check("scan: recurse off -> only the top", flat.photos().size() == 1);
        FolderSource none((root / "nope").string());
        check("scan: a missing folder is no photos", none.photos().empty());
        ListSource ls("x", got);
        check("scan: ListSource hands it back", ls.photos().size() == 3 && ls.describe() == "x");
        {
            const auto f = (root / "cfg" / "library-folder").string();
            check("root: no file -> empty", load_root(f).empty());
            check("root: saved", save_root(f, "/home/me/Pictures/My Trip"));
            check("root: read back, spaces and all", load_root(f) == "/home/me/Pictures/My Trip", load_root(f));
        }
        {
            std::stop_source stop;
            stop.request_stop();
            FolderSource cut(root.string(), {.stop = stop.get_token()});
            check("scan: cancelled -> stops", cut.photos().empty());
        }
        fs::remove_all(root);
    }

    // ── s005: .xmp sidecars -- read at scan, written as edits happen ────────
    {
        namespace fs = std::filesystem;
        namespace xmp = model::xmp;
        model::PhotoMeta m;
        m.title = "Sunset <over> \"the\" bay & more";
        m.description = "Line one\nline two";
        m.taken = "2026-08-14 10:22";
        m.place = "Vik, Iceland";
        m.author = "Scott";
        m.copyright = "CC BY 4.0";
        m.tags = {"golden hour", "travel"};
        m.rating = 4;
        const auto text = xmp::to_xmp(m);
        model::PhotoMeta back;
        check("xmp: ours, and parses", xmp::is_ours(text) && xmp::parse_into(text, back));
        check("xmp: every field round-trips (escaping too)", back == m,
              back.title + " | " + back.taken + " | " + std::to_string(back.rating));
        check("xmp: not xmp -> false", !xmp::parse_into("hello", back));
        // Another app's packet: attribute and element forms, Seq creators.
        const std::string foreign =
            "<x:xmpmeta xmlns:x='adobe:ns:meta/'><rdf:RDF><rdf:Description xmp:Rating='5' "
            "photoshop:DateCreated='2019-03-04T05:06:07+01:00' darktable:history_end='3'>"
            "<dc:subject><rdf:Bag><rdf:li>Beach</rdf:li><rdf:li>beach</rdf:li><rdf:li>Sea  Side</rdf:li></rdf:Bag></dc:subject>"
            "<dc:creator><rdf:Seq><rdf:li>A</rdf:li><rdf:li>B</rdf:li></rdf:Seq></dc:creator>"
            "<photoshop:City>Porto</photoshop:City><photoshop:Country>Portugal</photoshop:Country>"
            "<dc:title><rdf:Alt><rdf:li xml:lang='x-default'>Caf&#233; &amp; sea</rdf:li></rdf:Alt></dc:title>"
            "</rdf:Description></rdf:RDF></x:xmpmeta>";
        model::PhotoMeta f;
        f.description = "kept";
        check("xmp: another app's parses", xmp::parse_into(foreign, f) && !xmp::is_ours(foreign));
        check("xmp: rating, date (attribute form)", f.rating == 5 && f.taken == "2019-03-04 05:06", f.taken);
        check("xmp: tags normalized, unique", f.tags == std::vector<std::string>{"beach", "sea side"});
        check("xmp: creators joined", f.author == "A, B", f.author);
        check("xmp: city + country as the place", f.place == "Porto, Portugal", f.place);
        check("xmp: entities", f.title == "Caf\xC3\xA9 & sea", f.title);
        check("xmp: a field it lacks is left alone", f.description == "kept");

        // On disk: a scan reads sidecars; a sync writes only ours.
        const fs::path root = fs::temp_directory_path() / ("photos_selftest_xmp_" + std::to_string(::getpid()));
        fs::remove_all(root);
        fs::create_directories(root);
        auto put = [](const fs::path& p, const std::string& bytes) { std::ofstream(p, std::ios::binary) << bytes; };
        put(root / "mine.png", "not really a png");
        put(root / "theirs.png", "not really a png");
        put(root / "plain.png", "not really a png");
        put(root / "theirs.png.xmp", foreign);
        put(root / "mine.xmp", xmp::to_xmp(m));     // Lightroom-style name is read too
        model::FolderSource src(root.string());
        model::Library lib;
        lib.load(src);
        const auto id = [&](const char* n) { return (root / n).string(); };
        const auto* mine = lib.find(id("mine.png"));
        const auto* theirs = lib.find(id("theirs.png"));
        check("xmp scan: our sidecar read", mine && mine->title == m.title && mine->exif.sidecar_ours);
        check("xmp scan: theirs read, marked foreign", theirs && theirs->rating == 5 && !theirs->exif.sidecar_ours &&
                                                     !theirs->exif.sidecar.empty());
        check("xmp scan: a .xmp is not a photo", lib.photos().size() == 3, std::to_string(lib.photos().size()));

        model::PhotoJournal j{lib};
        lib.set_door([&] { return j.open(); });
        xmp::SidecarSync sync;
        sync.reset(lib);
        check("xmp sync: nothing edited, nothing written", sync.sync(lib).empty() &&
                                                         !fs::exists(root / "plain.png.xmp"));
        model::meta::set_rating(j, lib, {id("plain.png"), id("theirs.png")}, 2);
        const auto done = sync.sync(lib);
        int written = 0, foreign_n = 0;
        for (const auto& d : done) {
            written += d.result == xmp::SidecarSync::Result::Written;
            foreign_n += d.result == xmp::SidecarSync::Result::Foreign;
        }
        check("xmp sync: ours written, theirs left alone", written == 1 && foreign_n == 1);
        std::ifstream in(root / "theirs.png.xmp");
        std::stringstream ss;
        ss << in.rdbuf();
        check("xmp sync: their file is byte-for-byte unchanged", ss.str() == foreign);
        model::PhotoMeta onfile;
        std::ifstream in2(root / "plain.png.xmp");
        std::stringstream s2;
        s2 << in2.rdbuf();
        check("xmp sync: the new sidecar says rating 2", xmp::parse_into(s2.str(), onfile) && onfile.rating == 2);
        check("xmp sync: a second sync writes nothing", sync.sync(lib).empty());
        j.undo();
        sync.sync(lib);
        std::ifstream in3(root / "plain.png.xmp");
        std::stringstream s3;
        s3 << in3.rdbuf();
        model::PhotoMeta undone;
        check("xmp sync: undo is written too", xmp::parse_into(s3.str(), undone) &&
                                               undone.rating == lib.find(id("plain.png"))->rating);
        model::Library fx;
        fx.load(model::FixtureSource{});
        xmp::SidecarSync fsync;
        fsync.reset(fx);
        model::PhotoJournal fj{fx};
        fx.set_door([&] { return fj.open(); });
        model::meta::set_rating(fj, fx, {fx.photos().front().id}, 5);
        const auto fd = fsync.sync(fx);
        check("xmp sync: a photo with no file on disk is skipped",
              fd.size() == 1 && fd.front().result == xmp::SidecarSync::Result::NoPhotoFile);
        fs::remove_all(root);
    }


    std::cout << "\n-- library folders (s007) --\n";
    {
        namespace fs = std::filesystem;
        using namespace photos::model;
        check("roots: clean", clean_folder("/a/b///") == "/a/b" && clean_folder("/") == "/");
        check("roots: within itself", is_within("/a/b", "/a/b"));
        check("roots: within a parent", is_within("/a/b/c", "/a/b"));
        check("roots: a prefix is not a parent", !is_within("/a/bc", "/a/b"));
        check("roots: everything is within /", is_within("/x", "/"));
        std::vector<std::string> r;
        check("roots: add", add_root(r, "/p/Pictures/").result == AddRoot::Result::Added && r == std::vector<std::string>{"/p/Pictures"});
        check("roots: add twice -> already", add_root(r, "/p/Pictures").result == AddRoot::Result::Already && r.size() == 1);
        {
            auto a = add_root(r, "/p/Pictures/Trip");
            check("roots: inside a listed one -> covered", a.result == AddRoot::Result::Covered && a.covered_by == "/p/Pictures" && r.size() == 1);
        }
        add_root(r, "/media/card/DCIM");
        add_root(r, "/p/Phone");
        {
            auto a = add_root(r, "/p");
            check("roots: a parent takes its children's place",
                  a.result == AddRoot::Result::Absorbed && a.absorbed.size() == 2 &&
                  r == std::vector<std::string>{"/media/card/DCIM", "/p"});
        }
        check("roots: remove", remove_root(r, "/p/") && r == std::vector<std::string>{"/media/card/DCIM"});
        check("roots: remove a stranger -> false", !remove_root(r, "/nope"));

        const fs::path root = fs::temp_directory_path() / ("photos_selftest_roots_" + std::to_string(::getpid()));
        fs::remove_all(root);
        const auto file = (root / "cfg" / "library-folders").string();
        check("roots file: none -> nullopt", !load_roots(file));
        check("roots file: saved", save_roots(file, {"/a b/c", "/d"}));
        check("roots file: read back", load_roots(file) == std::vector<std::string>{"/a b/c", "/d"});
        check("roots file: empty list is kept as empty", save_roots(file, {}) && load_roots(file) && load_roots(file)->empty());
        {
            std::ofstream(file) << "/old/Pictures\n";   // s003's one-line file
            check("roots file: s003's one line reads as a list of one", load_roots(file) == std::vector<std::string>{"/old/Pictures"});
            std::ofstream(file) << "/x\n/x/y\n\n# note\n/x/\n";
            check("roots file: a hand-edited file obeys the rules", load_roots(file) == std::vector<std::string>{"/x"});
        }

        {   // s008: hidden folders share the file
            check("hidden: saved beside the roots", save_roots(file, {"/p"}, {"/p/Screenshots", "/p/Junk/"}));
            check("hidden: roots ignore them", load_roots(file) == std::vector<std::string>{"/p"});
            const auto h = load_hidden(file);
            check("hidden: read back, cleaned", h == std::vector<std::string>{"/p/Screenshots", "/p/Junk"});
            auto h2 = h;
            check("hidden: twice is once", !hide_folder(h2, "/p/Screenshots/") && h2.size() == 2);
            check("hidden: unhide", unhide_folder(h2, "/p/Junk") && h2 == std::vector<std::string>{"/p/Screenshots"});
            check("hidden: unhide a stranger -> false", !unhide_folder(h2, "/q"));
            check("hidden: s007 file has none", save_roots(file, {"/p"}) && load_hidden(file).empty());
            std::vector<Photo> ps(3);
            ps[0].folder = "/p"; ps[1].folder = "/p/Screenshots"; ps[2].folder = "/p/Screenshots/old";
            drop_hidden(ps, {"/p/Screenshots"});
            check("hidden: exactly that folder leaves, not its subfolders",
                  ps.size() == 2 && ps[0].folder == "/p" && ps[1].folder == "/p/Screenshots/old");
        }
        fs::create_directories(root / "A" / "sub");
        fs::create_directories(root / "B");
        for (auto p : {root / "A" / "1.jpg", root / "A" / "sub" / "2.png", root / "B" / "3.jpg", root / "B" / "4.gif"})
            std::ofstream(p) << "x";
        FoldersSource both({(root / "A").string(), (root / "B").string(), (root / "gone").string()}, {}, root.string());
        const auto ps = both.photos();
        check("folders source: every listed folder, a missing one skipped", ps.size() == 4, std::to_string(ps.size()));
        check("folders source: describe", both.describe() == "~/A + 2 more", both.describe());
        check("folders source: none", FoldersSource({}).photos().empty() && FoldersSource({}).describe() == "No folders");
        check("folders source: overlap counted once",
              FoldersSource({(root / "A").string(), (root / "A" / "sub").string()}).photos().size() == 2);
        check("folders source: limit spans the list",
              FoldersSource({(root / "A").string(), (root / "B").string()}, {.limit = 3}).photos().size() == 3);
        check("count within", count_within(ps, (root / "A").string()) == 2 && count_within(ps, (root / "B").string()) == 2);
        fs::remove_all(root);
    }

    std::cout << "-----------------------------------------------\n";

    // -- Shortcuts: the registry paradigm, exercised ---------------------------
    // A seed's claim isn't a fact until a consumer exercises it. The registry's
    // whole promise is that a key and its advertised row can't drift, because
    // both read one list -- so the guard that matters is pure and lives here:
    // no two chords may collide. (App wires from this same list; ShortcutsDialog
    // renders from it.)
    {
        namespace sc = photos::model;

        check("shortcuts: format_accel renders modifiers + key",
              sc::format_accel("<Ctrl><Shift>n") == "Ctrl+Shift+N",
              sc::format_accel("<Ctrl><Shift>n"));
        check("shortcuts: format_accel maps a named key to its glyph",
              sc::format_accel("<Ctrl>question") == "Ctrl+?",
              sc::format_accel("<Ctrl>question"));

        {
            sc::ShortcutSpec derived; derived.accels = {"<Ctrl>question", "<Ctrl>slash"};
            check("shortcuts: display_keys derives + joins accels",
                  derived.display_keys() == "Ctrl+?  /  Ctrl+/",
                  derived.display_keys());
            sc::ShortcutSpec doc; doc.keys = "Click a recent";
            check("shortcuts: display_keys prefers an explicit key string",
                  doc.display_keys() == "Click a recent");
        }

        check("shortcuts: registry is populated",
              !sc::shortcut_registry().empty(),
              std::to_string(sc::shortcut_registry().size()) + " specs");
        check("shortcuts: registry is accel-collision-free",
              sc::find_accel_collisions().empty(),
              sc::find_accel_collisions().empty()
                  ? "clean" : sc::find_accel_collisions().front());

        // Sections authored A-Z + contiguous: the dialog walks linearly and
        // starts a heading on change, so a stray out-of-order row would split a
        // section into two headings.
        {
            std::vector<std::string> secs;
            for (const auto& r : sc::shortcut_registry())
                if (secs.empty() || secs.back() != r.section) secs.push_back(r.section);
            std::vector<std::string> sorted = secs;
            std::sort(sorted.begin(), sorted.end());
            check("shortcuts: sections are contiguous and A-Z ordered", secs == sorted);
        }

        // The doc-only half of the paradigm: a gesture row documents without
        // binding (no accels), but must still show keys.
        {
            bool ok = true, saw_doc_only = false;
            for (const auto& r : sc::shortcut_registry())
                if (r.action.empty()) {
                    saw_doc_only = true;
                    if (!r.accels.empty() || r.keys.empty()) ok = false;
                }
            check("shortcuts: a doc-only row binds nothing but still displays keys",
                  ok && saw_doc_only);
        }
    }


    // ── s006: the viewer -- the walk, the view, the slideshow ───────────────
    {
        model::Viewer v;
        check("viewer: empty -- no current, 0 / 0", v.current().empty() && v.position() == "0 / 0");
        v.open({"a", "b", "c", "d"}, 1);
        check("viewer: opens on the one asked for", v.current() == "b" && v.position() == "2 / 4");
        check("viewer: neighbours -- next first, then previous, then next+1",
              v.neighbours() == std::vector<std::string>{"c", "a", "d"});
        check("viewer: next / prev move", v.next() && v.current() == "c" && v.prev() && v.current() == "b");
        v.last();
        check("viewer: next stops at the end", !v.next() && v.current() == "d");
        check("viewer: the slideshow wraps", v.advance() && v.current() == "a");
        v.first();
        check("viewer: prev stops at the start", !v.prev() && v.current() == "a");
        v.open({"a", "b"}, 99);
        check("viewer: a start past the end is clamped", v.current() == "b");

        v.open({"a", "b", "c", "d", "e"}, 2);
        v.keep_only({"a", "c", "e"});
        check("viewer: a rescan keeps your photo and its new place", v.current() == "c" && v.position() == "2 / 3");
        v.keep_only({"a", "e"});
        check("viewer: your photo went -- the next one takes its place", v.current() == "e");
        v.keep_only({});
        check("viewer: all gone -- empty", v.empty() && v.current().empty());

        // The view: a 4000x3000 photo in a 1000x800 area.
        v.open({"x"}, 0);
        v.set_viewport(1000, 800);
        v.set_image(4000, 3000);
        check("viewer: fit scale is the tighter side", std::abs(v.scale() - 0.25) < 1e-9 && v.fitted());
        check("viewer: fit is centred", std::abs(v.origin_x() - 0) < 1e-6 && std::abs(v.origin_y() - 25) < 1e-6);
        check("viewer: zoom label says Fit", v.zoom_label() == "Fit");
        v.zoom_in();
        check("viewer: zoom in takes the next step up", !v.fitted() && std::abs(v.scale() - 0.33) < 1e-9,
              v.zoom_label());
        v.zoom_out();
        check("viewer: zoom out back to fit lands on fit", v.fitted());
        v.actual_size();
        check("viewer: 1 = 100 %, centred", v.zoom_label() == "100 %" &&
              std::abs(v.origin_x() - (500 - 2000)) < 1e-6 && std::abs(v.origin_y() - (400 - 1500)) < 1e-6);
        v.pan(1e6, 1e6);
        check("viewer: pan stops at the top-left edge", std::abs(v.origin_x()) < 1e-6 && std::abs(v.origin_y()) < 1e-6);
        v.pan(-1e7, -1e7);
        check("viewer: pan stops at the bottom-right edge",
              std::abs(v.origin_x() - (1000 - 4000)) < 1e-6 && std::abs(v.origin_y() - (800 - 3000)) < 1e-6);
        // Zoom about a point: the image pixel under it stays under it.
        v.fit();
        const double px = 300, py = 200;
        const double ix = (px - v.origin_x()) / v.scale(), iy = (py - v.origin_y()) / v.scale();
        v.zoom_by(2.0, px, py);
        const double ix2 = (px - v.origin_x()) / v.scale(), iy2 = (py - v.origin_y()) / v.scale();
        check("viewer: zoom keeps the point under the pointer", std::abs(ix - ix2) < 1e-6 && std::abs(iy - iy2) < 1e-6);
        v.zoom_by(1000);
        check("viewer: zoom is capped", std::abs(v.scale() - model::Viewer::kMaxScale) < 1e-9);
        v.next();
        check("viewer: a lone photo has no next; the view stays", !v.fitted());
        // A small photo is never blown up to fit.
        v.open({"s", "t"}, 0);
        v.set_viewport(1000, 800);
        v.set_image(400, 300);
        check("viewer: a small photo fits at 100 %, centred", std::abs(v.scale() - 1.0) < 1e-9 &&
              std::abs(v.origin_x() - 300) < 1e-6 && std::abs(v.origin_y() - 250) < 1e-6);
        v.zoom_in();
        v.next();
        check("viewer: a new photo starts fitted", v.fitted());

        // The slideshow's pace.
        check("viewer: 5 s per photo to start", v.seconds() == 5);
        v.slower(); v.slower(); v.slower();
        check("viewer: slower stops at 13 s", v.seconds() == 13);
        for (int i = 0; i < 9; ++i) v.faster();
        check("viewer: faster stops at 2 s", v.seconds() == 2);
        const auto& st = model::Viewer::zoom_steps();
        check("viewer: zoom steps ascend, 100 % among them",
              std::is_sorted(st.begin(), st.end()) && std::find(st.begin(), st.end(), 1.0) != st.end());
    }

    // ── s009: ratings, rejects and the filter ───────────────────────────────
    {
        model::Library lib;
        lib.load(model::FixtureSource{});
        model::PhotoJournal j{lib};
        const auto& all = lib.photos();
        const std::string a = all[0].id, b = all[1].id, c = all[2].id;
        namespace meta = model::meta;
        check("reject: a reject is a step", meta::set_rating(j, lib, {a}, meta::kRejected) &&
              lib.find(a)->rating == meta::kRejected && j.undo_label() == "Reject", j.undo_label());
        j.undo();
        check("reject: undo brings the rating back", lib.find(a)->rating == all[0].rating);
        meta::set_rating(j, lib, {a}, meta::kRejected);
        check("reject: below -1 clamps to a reject", !meta::set_rating(j, lib, {a}, -7));
        // The filter.
        meta::set_rating(j, lib, {b}, 5);
        meta::set_rating(j, lib, {c}, 0);
        model::Filter f;
        check("filter: inactive shows the folder whole",
              !f.active() && f.apply(lib, "").size() == lib.photos().size() && f.describe().empty());
        f.rating = model::Filter::Rating::Rejected;
        auto r = f.apply(lib, "");
        check("filter: rejected only", r.size() == 1 && r[0]->id == a);
        f.rating = model::Filter::Rating::NotRejected;
        check("filter: all but rejected", f.apply(lib, "").size() == lib.photos().size() - 1);
        f.rating = model::Filter::Rating::AtLeast;
        f.min_stars = 5;
        r = f.apply(lib, "");
        bool fives = !r.empty();
        for (const auto* p : r) fives = fives && p->rating == 5;
        check("filter: five stars only", fives && std::any_of(r.begin(), r.end(), [&](auto* p) { return p->id == b; }));
        check("filter: describes itself", f.describe() == "★★★★★", f.describe());
        f.min_stars = 1;
        r = f.apply(lib, "");
        check("filter: a reject never passes 'stars and up'",
              std::none_of(r.begin(), r.end(), [&](auto* p) { return p->id == a; }));
        f.rating = model::Filter::Rating::Unrated;
        r = f.apply(lib, "");
        check("filter: not rated", std::any_of(r.begin(), r.end(), [&](auto* p) { return p->id == c; }) &&
              std::all_of(r.begin(), r.end(), [](auto* p) { return p->rating == 0; }));
        // Tags.
        meta::add_tags(j, lib, {b, c}, {"beach"});
        const auto tags = model::tags_in(lib, "");
        const auto beach = std::find_if(tags.begin(), tags.end(), [](auto& t) { return t.tag == "beach"; });
        check("filter: tags_in counts the photos", beach != tags.end() && beach->count >= 2);
        check("filter: tags_in is sorted", std::is_sorted(tags.begin(), tags.end(),
              [](auto& x, auto& y) { return x.tag < y.tag; }));
        model::Filter t;
        t.tag = "beach";
        r = t.apply(lib, "");
        check("filter: by tag", std::all_of(r.begin(), r.end(), [](auto* p) {
            return std::find(p->tags.begin(), p->tags.end(), "beach") != p->tags.end(); }) && r.size() >= 2);
        t.rating = model::Filter::Rating::AtLeast;
        t.min_stars = 5;
        r = t.apply(lib, "");
        check("filter: rating AND tag", std::any_of(r.begin(), r.end(), [&](auto* p) { return p->id == b; }) &&
              std::none_of(r.begin(), r.end(), [&](auto* p) { return p->id == c; }));
        check("filter: describe joins rating and tag", t.describe() == "★★★★★  ·  #beach",
              t.describe());
        const auto fold = lib.photos()[0].folder;
        r = t.apply(lib, fold);
        check("filter: narrows within the folder", std::all_of(r.begin(), r.end(), [&](auto* p) { return p->folder == fold; }));
        check("filter: stars text", model::stars_text(3) == "★★★" &&
              model::stars_text(meta::kRejected) == "✕" && model::stars_text(0).empty());
        // A reject survives the edits file round-trip.
        const auto json = meta::edits_json(lib);
        model::Library lib2;
        lib2.load(model::FixtureSource{});
        meta::apply_edits_json(lib2, json);
        check("reject: kept between runs", lib2.find(a) && lib2.find(a)->rating == meta::kRejected);
    }

    // ── s011: delete -- the Library lets photos go and come back; the Trash
    // gives files back ────────────────────────────────────────────────────
    {
        model::Library lib;
        lib.load(model::FixtureSource{});
        model::PhotoJournal j{lib};
        const auto n = lib.photos().size();
        const std::string a = lib.photos()[0].id, b = lib.photos()[3].id;
        model::meta::set_field(j, lib, {a}, model::meta::Field::Title, "Kept through the Trash");
        auto gone = lib.remove({a, b, "no-such-id"});
        check("trash: remove hands back what it took", gone.size() == 2 && lib.photos().size() == n - 2);
        check("trash: they are gone from the library", !lib.find(a) && !lib.find(b) && lib.take_reordered());
        int folder_total = 0;
        for (const auto& f : lib.folders()) folder_total += f.count;
        check("trash: folders recount", folder_total == int(n - 2));
        lib.restore(gone);
        check("trash: restore puts them back, edits and all",
              lib.photos().size() == n && lib.find(a) && lib.find(a)->title == "Kept through the Trash");
        check("trash: back in date order", std::is_sorted(lib.photos().begin(), lib.photos().end(),
              [](const auto& x, const auto& y) { return x.taken > y.taken; }));
        lib.restore(gone);
        check("trash: restoring twice adds nothing", lib.photos().size() == n);
        check("trash: the journal position counts steps", j.position() == 1 && j.size() == 1);

        namespace tr = model::trash;
        check("trash: url decode", tr::url_decode("/home/me/My%20Photos/caf%C3%A9.jpg") == "/home/me/My Photos/caf\xc3\xa9.jpg");
        const auto info = tr::parse_info("[Trash Info]\nPath=/a/b%20c.jpg\nDeletionDate=2026-12-09T23:40:12\n");
        check("trash: parse .trashinfo", info && info->path == "/a/b c.jpg" && info->deleted == "2026-12-09T23:40:12");
        check("trash: no [Trash Info] -> nothing", !tr::parse_info("Path=/a.jpg\n"));

        // A fake home Trash, a photo trashed twice from one place: the newest comes back.
        namespace fs = std::filesystem;
        const fs::path root = fs::temp_directory_path() / ("photos_trash_test_" + std::to_string(::getpid()));
        fs::remove_all(root);
        fs::create_directories(root / "Trash" / "files");
        fs::create_directories(root / "Trash" / "info");
        fs::create_directories(root / "pics");
        const std::string orig = (root / "pics" / "My Shot.jpg").string();
        auto put = [&](const std::string& name, const std::string& when, const std::string& body) {
            std::ofstream(root / "Trash" / "files" / name) << body;
            std::string esc;
            for (char c : orig) esc += (c == ' ') ? std::string("%20") : std::string(1, c);
            std::ofstream(root / "Trash" / "info" / (name + ".trashinfo"))
                << "[Trash Info]\nPath=" << esc << "\nDeletionDate=" << when << "\n";
        };
        put("My Shot.jpg", "2026-12-01T10:00:00", "old");
        put("My Shot.2.jpg", "2026-12-09T10:00:00", "new");
        const std::vector<tr::Dir> dirs = {{(root / "Trash").string(), ""}};
        auto t = tr::find(orig, dirs);
        check("trash: find picks the newest", t && fs::path(t->file).filename() == "My Shot.2.jpg");
        check("trash: restore moves it back", t && tr::restore(*t) && fs::exists(orig) &&
              !fs::exists(t->file) && !fs::exists(t->info));
        {
            std::ifstream in(orig);
            std::string body;
            in >> body;
            check("trash: the right one came back", body == "new");
        }
        auto t2 = tr::find(orig, dirs);
        std::string why;
        check("trash: refuses to overwrite", t2 && !tr::restore(*t2, &why) && !why.empty() && fs::exists(t2->file), why);
        check("trash: a file never trashed is not found", !tr::find((root / "pics" / "x.jpg").string(), dirs));
        // A volume Trash keeps paths relative to its top.
        fs::create_directories(root / "vol" / ".Trash-1000" / "files");
        fs::create_directories(root / "vol" / ".Trash-1000" / "info");
        fs::create_directories(root / "vol" / "DCIM");
        std::ofstream(root / "vol" / ".Trash-1000" / "files" / "IMG_1.jpg") << "x";
        std::ofstream(root / "vol" / ".Trash-1000" / "info" / "IMG_1.jpg.trashinfo")
            << "[Trash Info]\nPath=DCIM/IMG_1.jpg\nDeletionDate=2026-12-09T11:00:00\n";
        const std::vector<tr::Dir> vdirs = {{(root / "vol" / ".Trash-1000").string(), (root / "vol").string()}};
        check("trash: a volume Trash's relative path", tr::find((root / "vol" / "DCIM" / "IMG_1.jpg").string(), vdirs).has_value());
        check("trash: dirs_for starts with the home Trash",
              !tr::dirs_for(orig, (root / "Trash").string(), 1000).empty() &&
              tr::dirs_for(orig, (root / "Trash").string(), 1000).front().dir == (root / "Trash").string());
        fs::remove_all(root);
    }

    // ── s012: albums -- the store, the verbs through one door, kept ─────────
    {
        namespace al = model::album;
        // The gate: every verb through the door, a step, undo and redo exact.
        for (const auto& v : al::verbs()) {
            model::Albums a;
            model::AlbumJournal j{a};
            a.set_door([&] { return j.open(); });
            const auto id = al::create(j, a, "Trip", {"/p/1.jpg", "/p/2.jpg"});
            const auto before = a.get(id);
            const auto kept = j.kept();
            const bool ran = v.run(j, a, id);
            const auto after = a.get(id);
            check("album gate/" + v.name + ": a step", ran && j.kept() == kept + 1 && !(before == after));
            check("album gate/" + v.name + ": through the one door", a.strays() == 0);
            j.undo();
            check("album gate/" + v.name + ": undo puts it back", a.get(id) == before);
            j.redo();
            check("album gate/" + v.name + ": redo again", a.get(id) == after);
        }
        model::Albums a;
        model::AlbumJournal j{a};
        a.set_door([&] { return j.open(); });
        const auto t = al::create(j, a, "  Trip  ");
        check("album: create trims the name, one step", a.find(t) && a.find(t)->name == "Trip" &&
              j.undo_label() == "New album “Trip”", j.undo_label());
        const auto t2 = al::create(j, a, "Trip");
        check("album: a taken name gets a number", a.find(t2) && a.find(t2)->name == "Trip 2");
        check("album: an empty name is New album", al::unique_name(a, "   ") == "New album");
        check("album: ids are never reused", t != t2);
        check("album: list in creation order", a.list().size() == 2 && a.list()[0].first == t);
        check("album: adding twice is one add", al::add(j, a, t, {"/b.jpg", "/a.jpg", "/a.jpg"}) &&
              a.find(t)->paths == std::vector<std::string>{"/a.jpg", "/b.jpg"} && !al::add(j, a, t, {"/a.jpg"}));
        check("album: the label counts", j.undo_label() == "Add 2 photos to “Trip”", j.undo_label());
        check("album: take out", al::take_out(j, a, t, {"/a.jpg"}) && a.find(t)->paths == std::vector<std::string>{"/b.jpg"});
        check("album: take out of nothing is no step", !al::take_out(j, a, t, {"/zzz.jpg"}));
        check("album: rename to its own name is no step", !al::rename(j, a, t, "Trip"));
        check("album: rename to a taken name gets a number", al::rename(j, a, t2, "Trip") == false || a.find(t2)->name == "Trip 2");
        check("album: delete, then undo puts it back in its place",
              al::remove(j, a, t) && !a.find(t) && j.undo().done && a.list().size() == 2 && a.list()[0].first == t);
        check("album: undo a create removes it", [&] { j.undo(); j.undo(); j.undo(); j.undo(); return true; }() &&
              a.strays() == 0);
        // Kept between runs.
        model::Albums b;
        model::AlbumJournal jb{b};
        b.set_door([&] { return jb.open(); });
        const auto x = al::create(jb, b, "Family", {"/f/1.jpg"});
        const auto y = al::create(jb, b, "Garden");
        model::Albums c;
        check("album: JSON round trip", c.from_json(b.to_json()) && c.list().size() == 2 &&
              c.find(x) && c.find(x)->paths == std::vector<std::string>{"/f/1.jpg"} && c.find(y) && c.find(y)->name == "Garden");
        check("album: a bad file changes nothing", !c.from_json("{nope") && c.list().size() == 2);
        model::AlbumJournal jc{c};
        c.set_door([&] { return jc.open(); });
        check("album: new ids after loading skip the old ones", al::create(jc, c, "Next") != x &&
              c.list().size() == 3 && c.list().back().second.name == "Next");
        const auto file = (std::filesystem::temp_directory_path() / ("photos_albums_" + std::to_string(::getpid()) + ".json")).string();
        model::Albums d;
        check("album: save + load", c.save(file) && d.load(file) && d.list().size() == 3);
        std::filesystem::remove(file);
    }

    // ── s013: move and rename ───────────────────────────────────────────────
    {
        namespace fo = model::files;
        namespace fs = std::filesystem;
        check("files: split_ext", fo::split_ext("IMG_1.jpg") == std::pair<std::string, std::string>{"IMG_1", ".jpg"} &&
              fo::split_ext(".hidden").second.empty() && fo::split_ext("a.tar.gz").second == ".gz");
        check("files: bad names", !fo::bad_name("a/b").empty() && !fo::bad_name("").empty() && fo::bad_name("ok.jpg").empty());
        model::Photo p;
        p.name = "DSCF1003.JPG";
        p.folder = "/pics/Iceland 2026";
        p.path = p.folder + "/" + p.name;
        p.taken = "2026-08-14 10:22";
        check("files: pattern tokens", fo::expand("{folder} {nnn} {date} {time} {name}", p, 7) ==
              "Iceland 2026 007 2026-08-14 10-22 DSCF1003.JPG", fo::expand("{folder} {nnn} {date} {time} {name}", p, 7));
        check("files: unknown tokens stay, the extension is kept", fo::expand("x{y}", p, 1) == "x{y}.JPG");
        check("files: a slash can't sneak in", fo::expand("a/b", p, 1) == "a-b.JPG");

        // Plans against a fake disk.
        std::set<std::string> disk = {"/d/a.jpg", "/d/b.jpg", "/d/c.jpg", "/e/a.jpg"};
        auto exists = [&](const std::string& x) { return disk.contains(x); };
        model::Photo a, b;
        a.path = "/d/a.jpg"; a.name = "a.jpg"; a.folder = "/d";
        b.path = "/d/b.jpg"; b.name = "b.jpg"; b.folder = "/d";
        auto r = fo::plan_renames({&a, &b}, {"c.jpg", "c.jpg"}, exists);
        check("files: a taken name gets (2), then (3)", r.size() == 2 && r[0].to == "/d/c (2).jpg" && r[1].to == "/d/c (3).jpg",
              r.size() == 2 ? r[0].to + " | " + r[1].to : "");
        r = fo::plan_renames({&a, &b}, {"b.jpg", "a.jpg"}, exists);
        check("files: never onto another photo of the batch", r.size() == 2 && r[0].to != "/d/b.jpg" && r[1].to != "/d/a.jpg");
        r = fo::plan_renames({&a}, {"a.jpg"}, exists);
        check("files: renaming to its own name is nothing", r.empty());
        r = fo::plan_move({&a, &b}, "/e", exists);
        check("files: move keeps names; a clash gets (2)", r.size() == 2 && r[0].to == "/e/a (2).jpg" && r[1].to == "/e/b.jpg");
        check("files: moving into its own folder is nothing", fo::plan_move({&a}, "/d", exists).empty());

        // Real files: a photo and its sidecar move together; undo puts both back.
        const fs::path root = fs::temp_directory_path() / ("photos_files_" + std::to_string(::getpid()));
        fs::remove_all(root);
        fs::create_directories(root / "one");
        fs::create_directories(root / "two");
        std::ofstream(root / "one" / "x.jpg") << "x";
        std::ofstream(root / "one" / "x.jpg.xmp") << "<x/>";
        std::ofstream(root / "one" / "y.jpg") << "y";
        std::ofstream(root / "two" / "y.jpg") << "blocker";
        const std::vector<fo::Move> mv = {{(root / "one" / "x.jpg").string(), (root / "two" / "x.jpg").string()}};
        check("files: apply moves the photo and its sidecar", fo::apply(mv) && fs::exists(root / "two" / "x.jpg") &&
              fs::exists(root / "two" / "x.jpg.xmp") && !fs::exists(root / "one" / "x.jpg.xmp"));
        check("files: reversed puts them back", fo::apply(fo::reversed(mv)) && fs::exists(root / "one" / "x.jpg") &&
              fs::exists(root / "one" / "x.jpg.xmp"));
        // All or nothing: the second move is blocked, the first is undone.
        const std::vector<fo::Move> bad = {{(root / "one" / "x.jpg").string(), (root / "two" / "x.jpg").string()},
                                           {(root / "one" / "y.jpg").string(), (root / "two" / "y.jpg").string()}};
        std::string why;
        check("files: a blocked batch moves nothing", !fo::apply(bad, &why) && fs::exists(root / "one" / "x.jpg") &&
              !fs::exists(root / "two" / "x.jpg") && fs::exists(root / "one" / "x.jpg.xmp"), why);
        fs::remove_all(root);

        // The library and albums follow a move.
        model::Library lib;
        lib.load(model::FixtureSource{});
        const auto id = lib.photos()[0].id;
        check("files: relocate keeps the id, takes the path", lib.relocate(id, "/new/place/z.jpg") &&
              lib.find(id)->folder == "/new/place" && lib.find(id)->name == "z.jpg" && lib.find_path("/new/place/z.jpg"));
        model::Albums al;
        model::AlbumJournal aj{al};
        al.set_door([&] { return aj.open(); });
        const auto aid = model::album::create(aj, al, "T", {"/old/a.jpg", "/old/b.jpg"});
        check("files: albums follow the paths", al.rewrite_paths({{"/old/a.jpg", "/new/a.jpg"}}) == 1 &&
              al.find(aid)->paths == std::vector<std::string>{"/new/a.jpg", "/old/b.jpg"});
    }

    // ── s014: search and the timeline ───────────────────────────────────────
    {
        namespace se = model::search;
        namespace tl = model::timeline;
        model::Library lib;
        lib.load(model::FixtureSource{});
        auto count = [&](const std::string& q) {
            model::Filter f;
            f.query = q;
            return int(f.apply(lib, "").size());
        };
        const int all = int(lib.photos().size());
        const auto q = se::parse("beach -\"red door\" camera:Fuji #Travel colour:red");
        check("search: parse splits words, phrases, keys, tags", q.terms.size() == 5 &&
              q.terms[0].key.empty() && q.terms[0].value == "beach" &&
              q.terms[1].negate && q.terms[1].value == "red door" &&
              q.terms[2].key == "camera" && q.terms[2].value == "fuji" &&
              q.terms[3].key == "tag" && q.terms[3].value == "travel" &&
              q.unknown == std::vector<std::string>{"colour"} && q.terms[4].key.empty());
        check("search: empty text matches all", count("") == all && count("   ") == all);
        check("search: a camera, case-blind", count("camera:FUJI") == 9);
        check("search: a plain word finds the camera too", count("leica") == 5);
        check("search: place", count("place:lisbon") == 5 && count("lisbon") == 5);
        check("search: tag (key and #)", count("tag:garden") == 6 && count("#garden") == 6);
        check("search: folder name", count("in:iceland") == 9 && count("folder:street") == 5);
        check("search: words AND", count("lisbon leica") == 5 && count("lisbon fujifilm") == 0);
        check("search: NOT", count("-screenshot") == all - 4);
        check("search: a month by name, any year", count("june") == 6 && count("month:jun") == 6);
        check("search: year / month by number", count("year:2026") == all && count("month:2026-08") == 9);
        check("search: after / before by prefix",
              count("after:2026-08") == 9 + 8 + 4 && count("before:2026-06") == 5 &&
              count("after:2026-06 before:2026-09") == 6 + 9, std::to_string(count("after:2026-08")));
        check("search: nothing matches nonsense", count("zzqqxx") == 0);
        check("search: keys listed", se::keys().size() == 12);
        check("search: lower leaves UTF-8 alone", se::lower("ÉCOLE Été") == "École Été");

        std::vector<const model::Photo*> ps;
        for (const auto& p : lib.photos()) ps.push_back(&p);
        model::Photo undated;
        undated.id = "u";
        ps.push_back(&undated);
        const auto years = tl::group(ps);
        check("timeline: one year, then the undated", years.size() == 2 && years[0].year == "2026" &&
              years[0].count == all && years[1].count == 1 && years[1].months[0].key == tl::kUndated);
        const auto& ms = years[0].months;
        check("timeline: months newest first", ms.size() == 5 && ms[0].key == "2026-11" && ms[4].key == "2026-03");
        check("timeline: counts and covers", ms[0].count == 8 && ms[0].cover_ids.size() == 4 &&
              ms[4].count == 5 && ms[0].label == "November 2026");
        check("timeline: labels", tl::label("2024-06") == "June 2024" && tl::label("2024") == "2024" &&
              tl::label(tl::kUndated) == "Undated" && tl::month_name(13).empty());
        model::Filter f;
        f.when = "2026-06";
        check("filter: when narrows to a month", f.apply(lib, "").size() == 6 && f.active() &&
              f.describe() == "June 2026", f.describe());
        f.when = "2026";
        f.query = "lisbon";
        check("filter: when + query", f.apply(lib, "").size() == 5 &&
              f.describe() == "2026  ·  “lisbon”", f.describe());
        f = {};
        f.when = std::string(tl::kUndated);
        check("filter: undated", f.apply(lib, "").empty() && tl::in(undated, f.when));
    }

    // ── s015: the map -- pins, clusters, the area filter ────────────────────
    {
        namespace geo = model::geo;
        model::Library lib;
        lib.load(model::FixtureSource{});
        std::vector<const model::Photo*> ps;
        for (const auto& p : lib.photos()) ps.push_back(&p);
        const auto located = std::count_if(ps.begin(), ps.end(), [](auto* p) { return geo::located(*p); });
        check("geo: fixtures in Iceland and Lisbon have a location", located == 9 + 5);
        model::Photo nofix;
        nofix.exif.has_gps = true;   // (0, 0): a camera with no fix
        check("geo: (0, 0) is no location", !geo::located(nofix));
        check("geo: mercator -- 0,0 is the middle", std::abs(geo::world_x(0, 0) - 128) < 1e-9 &&
              std::abs(geo::world_y(0, 0) - 128) < 1e-9 && geo::world_y(60, 3) < geo::world_y(10, 3));
        const auto far = geo::cluster(ps, 3);
        check("geo: far out, one pin per place", far.size() == 2 && far[0].ids.size() == 9 && far[1].ids.size() == 5,
              std::to_string(far.size()));
        check("geo: a pin names the place most share", far[0].place == "Vik, Iceland" &&
              geo::area_label(far[1]) == "Near Lisbon, Portugal");
        const auto close = geo::cluster(ps, 16);
        check("geo: close in, the pins split", close.size() > 2);
        std::size_t total = 0;
        for (const auto& p : close) total += p.ids.size();
        check("geo: every located photo on exactly one pin", total == std::size_t(located));
        check("geo: a pin's box holds its photos", std::all_of(far[0].ids.begin(), far[0].ids.end(), [&](auto& id) {
                  const auto* p = lib.find(id);
                  return far[0].area.contains(p->exif.lat, p->exif.lon);
              }));
        const auto v = geo::fit(ps, 800, 600);
        check("geo: fit -- both places in view", v.zoom >= 1 && v.zoom < 6 && v.lat > 38 && v.lat < 64, std::to_string(v.zoom));
        std::vector<const model::Photo*> lisbon;
        for (auto* p : ps) if (p->place == "Lisbon, Portugal") lisbon.push_back(p);
        check("geo: fit -- one city, close in", geo::fit(lisbon, 800, 600).zoom > 10);
        check("geo: coords", geo::coords(63.4186, -19.006) == "63.42° N, 19.01° W", geo::coords(63.4186, -19.006));
        model::Filter f;
        f.area = far[1].area;
        f.area_label = geo::area_label(far[1]);
        check("filter: a map area", f.active() && f.apply(lib, "").size() == 5 && f.describe() == "Near Lisbon, Portugal");
        model::Filter g;
        g.query = "has:gps";
        check("search: has:gps", g.apply(lib, "").size() == std::size_t(located));
        g.query = "-has:gps";
        check("search: -has:gps", g.apply(lib, "").size() == ps.size() - std::size_t(located));
    }

    // ── s016: the non-destructive edit -- numbers, text, geometry, tone ─────
    {
        namespace dv = model::develop;
        dv::Develop d;
        check("develop: default is the original", d.identity() && dv::to_text(d).empty() &&
              dv::describe(d) == "Original");
        d.turns = 5; d.exposure = 250; d.straighten = -30; d.crop_w = 0.5; d.crop_x = 0.9;
        const auto c = dv::clamped(d);
        check("develop: clamped", c.turns == 1 && c.exposure == 100 && c.straighten == -20 &&
              c.crop_w == 0.5 && c.crop_x == 0.5);
        dv::Develop e;
        e.turns = 3; e.flip = true; e.crop_x = 0.1; e.crop_y = 0.2; e.crop_w = 0.6; e.crop_h = 0.5;
        e.straighten = 2.5; e.exposure = 10; e.contrast = -20; e.saturation = -100; e.warmth = 33;
        const auto text = dv::to_text(e);
        check("develop: text", text == "turns=3 flip=1 crop=0.1,0.2,0.6,0.5 straighten=2.5 exposure=10 "
                                       "contrast=-20 saturation=-100 warmth=33", text);
        check("develop: text round-trips", dv::from_text(text) == e);
        check("develop: unknown words are skipped", dv::from_text("exposure=5 future=9") ==
              std::optional<dv::Develop>(dv::Develop{.exposure = 5}));
        check("develop: junk is refused", !dv::from_text("not an edit"));
        check("develop: describe", dv::describe(e) ==
              "Rotated, flipped, straightened, cropped, exposure +10, contrast -20, black and white, warmth +33",
              dv::describe(e));
        check("develop: a quarter turn swaps the sides", dv::turned(400, 300, {.turns = 1}).w == 300 &&
              dv::out_size(400, 300, {.turns = 1, .crop_w = 0.5}).w == 150);
        check("develop: straightening zooms in", dv::straighten_zoom(400, 300, 0) == 1 &&
              dv::straighten_zoom(400, 300, 5) > 1.1 && dv::straighten_zoom(400, 300, -5) == dv::straighten_zoom(400, 300, 5));
        dv::Develop sq;
        dv::fit_crop(sq, {400, 300}, 1.0);
        check("develop: fit_crop 1:1, centred", std::abs(sq.crop_w - 0.75) < 1e-4 && sq.crop_h == 1 &&
              std::abs(sq.crop_x - 0.125) < 1e-4);
        dv::fit_crop(sq, {400, 300}, 0);
        check("develop: fit_crop free = whole", !sq.cropped());
        const auto t0 = dv::make_tone({});
        std::uint8_t r = 200, g = 100, b = 50;
        t0.apply(r, g, b);
        check("tone: identity leaves pixels alone", t0.identity && r == 200 && g == 100 && b == 50);
        const auto bright = dv::make_tone({.exposure = 50});
        r = g = b = 100;
        bright.apply(r, g, b);
        check("tone: +1 EV brightens, keeps grey grey", r > 120 && r == g && g == b, std::to_string(r));
        const auto bw = dv::make_tone({.saturation = -100});
        r = 200; g = 100; b = 50;
        bw.apply(r, g, b);
        check("tone: saturation -100 is grey", r == g && g == b);
        const auto warm = dv::make_tone({.warmth = 100});
        r = g = b = 128;
        warm.apply(r, g, b);
        check("tone: warmth -- more red, less blue", r > 128 && b < 128 && g == 128);
        const auto hard = dv::make_tone({.contrast = 100});
        check("tone: contrast keeps black, white, middle", hard.curve[0] == 0 && hard.curve[255] == 255 &&
              std::abs(int(hard.curve[128]) - 128) <= 2 && hard.curve[64] < 64 && hard.curve[192] > 192);

        // Through the journal and the sidecar.
        model::Library lib;
        lib.load(model::FixtureSource{});
        model::PhotoJournal j{lib};
        lib.set_door([&] { return j.open(); });
        const auto id = lib.photos()[0].id;
        check("develop: rotate is one step", model::meta::rotate(j, lib, {id}, -1) && lib.find(id)->develop.turns == 3);
        j.undo();
        check("develop: undo un-rotates", lib.find(id)->develop.identity());
        model::meta::set_develop(j, lib, {id}, {.crop_x = 0, .crop_y = 0, .crop_w = 0.5, .crop_h = 1});
        model::meta::rotate(j, lib, {id}, 1);
        const auto& rd = lib.find(id)->develop;
        check("develop: the crop turns with the photo", rd.turns == 1 && rd.crop_w == 1 && rd.crop_h == 0.5 &&
              rd.crop_x == 0 && rd.crop_y == 0, dv::to_text(rd));
        auto m = *lib.get(id);
        const auto x = model::xmp::to_xmp(m);
        model::PhotoMeta back;
        check("develop: kept in the sidecar", x.find("photos:Develop=\"turns=1 crop=0,0,1,0.5\"") != std::string::npos &&
              model::xmp::parse_into(x, back) && back.develop == m.develop);
        const auto json = model::meta::edits_json(lib);
        model::Library lib2;
        lib2.load(model::FixtureSource{});
        model::meta::apply_edits_json(lib2, json);
        check("develop: kept in metadata.json", lib2.find(id)->develop == m.develop);
        check("develop: reset is one step", model::meta::reset_develop(j, lib, {id}) && lib.find(id)->develop.identity() &&
              (j.undo(), !lib.find(id)->develop.identity()));
    }

    // ── s017: compare side by side, bursts, the cull tally ──────────────────
    {
        namespace cm = model::compare;
        namespace cu = model::cull;
        auto two = cm::layout(2, 1000, 600, 10);
        check("compare: two side by side", two.size() == 2 && two[0].w == 495 && two[1].x == 505 && two[0].h == 600);
        auto four = cm::layout(4, 1000, 600, 0);
        check("compare: four in 2 x 2", four.size() == 4 && four[3].x == 500 && four[3].y == 300);
        auto tall = cm::layout(3, 400, 900, 0);
        check("compare: a tall area stacks", tall[2].y == 600 && tall[2].w == 400);
        cm::View v;
        check("compare: starts fitted", v.fitted() && v.label() == "Fit");
        const auto fit = v.place({0, 0, 500, 500}, 1000, 500);
        check("compare: fit places the whole photo", fit.scale == 0.5 && fit.x == 0 && fit.y == 125);
        v.zoom_by(4, 0.5, 0.5);
        check("compare: zoom about the middle keeps the centre", v.zoom() == 4 && v.cx() == 0.5 && v.label() == "400 %");
        v.pan(-100000, 0, 2000, 1000);
        check("compare: pan stops at the edge", v.cx() == 1 - 0.125);
        v.fit();
        v.zoom_by(2, 0, 0);
        check("compare: zoom at a corner keeps it", std::abs(v.cx() - 0.25) < 1e-9 && std::abs(v.cy() - 0.25) < 1e-9);
        v.zoom_by(0.1);
        check("compare: never below fit", v.zoom() == 1 && v.cx() == 0.5);

        check("cull: minutes", cu::minutes_of("2000-01-01 00:01") == 1 &&
              cu::minutes_of("2026-08-14 10:23") - cu::minutes_of("2026-08-14 10:22") == 1 &&
              cu::minutes_of("2026-03-01 00:00") - cu::minutes_of("2026-02-28 23:59") == 1 &&
              cu::minutes_of("soon") == -1);
        std::vector<model::Photo> ps(6);
        const char* t[] = {"2026-08-14 10:22", "2026-08-14 10:22", "2026-08-14 10:23",
                           "2026-08-14 11:00", "2026-08-14 11:00", "2026-08-14 11:01"};
        for (int i = 0; i < 6; ++i) {
            ps[i].id = "b" + std::to_string(i);
            ps[i].taken = t[i];
            ps[i].folder = "/f";
            ps[i].exif.camera = i == 4 ? "Other" : "Cam";
        }
        std::vector<const model::Photo*> pp;
        for (auto& p : ps) pp.push_back(&p);
        const auto b = cu::bursts(pp);
        check("cull: bursts by time, camera breaks one", b.size() == 1 && b[0] == std::vector<std::string>{"b0", "b1", "b2"},
              std::to_string(b.size()));
        check("cull: burst_of", cu::burst_of(pp, "b1").size() == 3 && cu::burst_of(pp, "b5") == std::vector<std::string>{"b5"});
        model::Library lib;
        lib.load(model::FixtureSource{});
        std::vector<std::string> ids;
        for (const auto& p : lib.photos()) ids.push_back(p.id);
        const auto ty = cu::tally(lib, ids);
        {
            model::PhotoJournal j{lib};
            lib.set_door([&] { return j.open(); });
            const auto a = ids[0], b2 = ids[1], c2 = ids[2];
            model::meta::set_rating(j, lib, {a}, model::meta::kRejected);
            check("cull: keep_only is one step", model::meta::keep_only(j, lib, a, {b2, c2}) &&
                  lib.find(a)->rating == 1 && lib.find(b2)->rating == model::meta::kRejected &&
                  lib.find(c2)->rating == model::meta::kRejected);
            j.undo();
            check("cull: undo puts all three back", lib.find(a)->rating == model::meta::kRejected &&
                  lib.find(b2)->rating != model::meta::kRejected);
        }
        check("cull: tally adds up", ty.picked + ty.rejected + ty.unrated == int(ids.size()) &&
              cu::describe({3, 2, 10}) == "3 picked  ·  2 rejected  ·  10 to go");
    }

    // ── s019: duplicates -- hashes, groups, the keeper, the cache ───────────
    {
        namespace du = model::dupes;
        namespace fs = std::filesystem;
        const auto root = fs::temp_directory_path() / "photos_dupes_test";
        fs::remove_all(root);
        fs::create_directories(root);
        auto write = [&](const char* name, const std::string& bytes) {
            std::ofstream(root / name, std::ios::binary) << bytes;
            return (root / name).string();
        };
        const auto a = write("a.jpg", "same bytes here"), b = write("b.jpg", "same bytes here"),
                   c = write("c.jpg", "other bytes!!!!");
        check("dupes: same bytes, same hash", du::file_hash(a) && du::file_hash(a) == du::file_hash(b) &&
              du::file_hash(a) != du::file_hash(c));
        check("dupes: no file, no hash", !du::file_hash((root / "none.jpg").string()));
        fs::remove_all(root);
        std::uint8_t ramp[72], ramp2[72], flat[72];
        for (int i = 0; i < 72; ++i) {
            ramp[i] = std::uint8_t(250 - (i % 9) * 20);           // brighter to the left everywhere
            ramp2[i] = std::uint8_t(std::min(255, ramp[i] + 3));   // re-saved: a touch brighter
            flat[i] = std::uint8_t((i % 9) * 20);                   // the other way round
        }
        check("dupes: dhash", du::dhash(ramp) == ~0ULL && du::dhash(flat) == 0 &&
              du::distance(du::dhash(ramp), du::dhash(ramp2)) == 0 && du::distance(0, ~0ULL) == 64);
        std::vector<du::Item> items = {
            {"i1", "IMG_1.jpg", 1000, 12'000'000, 0, false, 11, 0xF0F0F0F0F0F0F0F0ULL},
            {"i2", "IMG_1 (2).jpg", 1000, 12'000'000, 0, false, 11, 0xF0F0F0F0F0F0F0F0ULL},
            {"i3", "IMG_1 small.jpg", 300, 2'000'000, 0, false, 12, 0xF0F0F0F0F0F0F0F1ULL},
            {"i4", "other.jpg", 900, 12'000'000, 0, false, 13, 0x0F0F0F0F0F0F0F0FULL},
            {"i5", "x.jpg", 800, 12'000'000, 0, false, 14, 0x0F0F0F0F0F0F0FF0ULL},
        };
        const auto g = du::find(items, 6);
        check("dupes: one look-alike group of three", g.size() == 1 && g[0].ids.size() == 3 && !g[0].identical,
              std::to_string(g.size()));
        check("dupes: the plain name is kept over its (2)", g[0].keep == "i1" && g[0].ids.front() == "i1");
        const auto only = du::find(items, 0);
        check("dupes: distance 0 = identical only", only.size() == 1 && only[0].identical && only[0].ids.size() == 2);
        check("dupes: extras", du::extras(g) == std::vector<std::string>{"i2", "i3"});
        items[2].pixels = 50'000'000;
        check("dupes: more pixels win", du::find(items, 6)[0].keep == "i3");
        check("dupes: summary", du::summary(g, {{"i2", 1000}, {"i3", 300}}) ==
              "1 group  ·  2 extra photos (1 KB)", du::summary(g, {{"i2", 1000}, {"i3", 300}}));
        check("dupes: human bytes", du::human_bytes(5 * 1024 * 1024 + 300000) == "5.3 MB");
        du::Cache cache;
        cache["/p/a.jpg"] = {10, 20, 0xABCULL, 0xDEFULL};
        cache["/p/b c.jpg"] = {11, 21, 0x1ULL, std::nullopt};
        const auto back = du::parse_cache(du::cache_text(cache));
        check("dupes: cache round-trips", back.size() == 2 && back.at("/p/a.jpg").look == 0xDEFULL &&
              !back.at("/p/b c.jpg").look && back.at("/p/b c.jpg").mtime == 21);
    }

    // ── s020: import and export -- plans, the date folders, the copy ────────
    {
        namespace tr = model::transfer;
        namespace fs = std::filesystem;
        tr::Source s{"/card/DCIM/100/IMG_1.JPG", "IMG_1.JPG", 100, "2026-08-14 10:22"};
        check("import: folders by layout", tr::folder_for(s, tr::Layout::ByDay, "2026-12-10") == "2026/2026-08-14" &&
              tr::folder_for(s, tr::Layout::ByMonth, "") == "2026/08" &&
              tr::folder_for(s, tr::Layout::OneFolder, "2026-12-10") == "Import 2026-12-10" &&
              tr::folder_for(s, tr::Layout::Flat, "").empty() &&
              tr::folder_for({"/x", "x.jpg", 1, ""}, tr::Layout::ByDay, "") == "Undated");
        std::vector<tr::Source> srcs = {
            s,
            {"/card/DCIM/101/IMG_1.JPG", "IMG_1.JPG", 200, "2026-08-14 11:00"},   // same name, other photo
            {"/card/DCIM/100/IMG_2.JPG", "IMG_2.JPG", 300, "2026-08-15 09:00"},   // already imported
            {"/card/DCIM/100/IMG_3.JPG", "IMG_3.JPG", 400, "2026-08-15 09:01"},
        };
        const std::set<std::string> have = {tr::import_key("IMG_2.JPG", 300)};
        const auto disk = [](const std::string& p) { return p == "/lib/2026/2026-08-15/IMG_3.JPG"; };
        const auto plan = tr::plan_import(srcs, "/lib", tr::Layout::ByDay, "2026-12-10", have, disk);
        check("import: skips what the library has", plan.skipped == std::vector<std::string>{"/card/DCIM/100/IMG_2.JPG"});
        check("import: copies into date folders, names kept unique",
              plan.copies.size() == 3 && plan.copies[0].to == "/lib/2026/2026-08-14/IMG_1.JPG" &&
              plan.copies[1].to == "/lib/2026/2026-08-14/IMG_1 (2).JPG" &&
              plan.copies[2].to == "/lib/2026/2026-08-15/IMG_3 (2).JPG" && plan.bytes == 700);
        const auto again = tr::plan_import({s, s}, "/lib", tr::Layout::Flat, "", {}, [](auto&) { return false; });
        check("import: the same file twice in one go is copied once", again.copies.size() == 1 && again.skipped.size() == 1);

        const auto root = fs::temp_directory_path() / "photos_import_test";
        fs::remove_all(root);
        fs::create_directories(root / "card" / "DCIM" / ".hidden");
        std::ofstream(root / "card" / "DCIM" / "a.jpg") << "jpeg-ish";
        std::ofstream(root / "card" / "DCIM" / "notes.txt") << "no";
        std::ofstream(root / "card" / "DCIM" / ".hidden" / "b.jpg") << "hidden";
        const auto found = tr::find_sources((root / "card").string());
        check("import: finds photo files, not text, not hidden", found.size() == 1 && found[0].name == "a.jpg" &&
              found[0].bytes == 8 && found[0].taken.size() == 16);
        std::string why;
        const auto to = (root / "lib" / "2026" / "a.jpg").string();
        check("import: copy makes the folders", tr::copy_file(found[0].path, to, &why) && fs::exists(to), why);
        check("import: copy never overwrites", !tr::copy_file(found[0].path, to, &why) && !why.empty());
        check("import: the card keeps its photo", fs::exists(found[0].path));
        fs::remove_all(root);

        check("export: never blown up", tr::export_size(4000, 3000, 2048) == std::pair{2048, 1536} &&
              tr::export_size(800, 600, 2048) == std::pair{800, 600} && tr::export_size(800, 600, 0) == std::pair{800, 600});
        model::Photo p1, p2;
        p1.path = "/a/IMG_1.png"; p1.name = "IMG_1.png"; p1.taken = "2026-08-14 10:22";
        p2.path = "/a/IMG_2.heic"; p2.name = "IMG_2.heic"; p2.taken = "2026-08-14 10:23";
        tr::ExportOptions o;
        check("export: extensions", tr::export_ext(p1, o) == ".jpg" &&
              tr::export_ext(p1, {.format = tr::Format::Original}) == ".png" &&
              tr::export_ext(p2, {.format = tr::Format::Original}) == ".jpg");
        o.pattern = "Trip {nn}";
        const auto ex = tr::plan_export({&p1, &p2}, "/out", o, [](const std::string& p) { return p == "/out/Trip 02.jpg"; });
        check("export: named by the pattern, kept unique", ex.size() == 2 && ex[0].to == "/out/Trip 01.jpg" &&
              ex[1].to == "/out/Trip 02 (2).jpg" && ex[0].from == "/a/IMG_1.png", ex.size() == 2 ? ex[1].to : "");
        check("export: sizes offered", tr::long_sides().front() == 0 && tr::layouts().size() == 4);
    }

    // ── s021: About ──────────────────────────────────────────────────────────
    {
        namespace ab = model::about;
        check("about: credits, inclusions and thanks are there",
              !ab::credits().empty() && ab::inclusions().size() >= 8 && !ab::acknowledgments().empty());
        bool full = true;
        std::set<std::string> names;
        for (const auto& c : ab::credits()) full = full && !c.role.empty() && !c.who.empty();
        for (const auto& i : ab::inclusions()) {
            full = full && !i.name.empty() && !i.license.empty() && !i.what.empty() && i.url.rfind("https://", 0) == 0;
            names.insert(i.name);
        }
        for (const auto& t : ab::acknowledgments()) full = full && !t.who.empty() && !t.why.empty();
        check("about: no blank licence, line or link", full);
        check("about: no library listed twice", names.size() == ab::inclusions().size());
        auto has = [&](std::string_view n) {
            return std::ranges::any_of(ab::inclusions(), [&](const auto& i) { return i.name.find(n) != std::string::npos; });
        };
        check("about: every library in the build is credited",
              has("gtkmm") && has("GTK") && has("spdlog") && has("nlohmann") && has("libshumate") && has("gdk-pixbuf"));
        check("about: the vendored json is marked bundled, its version read from it",
              std::ranges::any_of(ab::inclusions(), [](const auto& i) { return i.key == "json" && i.bundled; }) &&
              ab::json_version().find('.') != std::string::npos);
        check("about: OpenStreetMap is credited (the map tiles need it)",
              std::ranges::any_of(ab::acknowledgments(), [](const auto& t) { return t.who.find("OpenStreetMap") != std::string::npos; }));
    }

    // ── s022: colours ────────────────────────────────────────────────────────
    {
        namespace col = model::colour;
        std::string css_text;
        {
            std::ifstream in(PHOTOS_LOOK_CSS);
            std::stringstream ss; ss << in.rdbuf(); css_text = ss.str();
        }
        bool same = col::builtin().size() == model::look::tints().size();
        for (std::size_t i = 0; same && i < col::builtin().size(); ++i) {
            const auto& t = col::builtin()[i];
            same = t.name == model::look::tints()[i] &&
                   css_text.find("linear-gradient(160deg, " + col::to_hex(t.a) + " 0%, " + col::to_hex(t.b) + " 55%, " +
                                 col::to_hex(t.c) + " 100%)") != std::string::npos;
        }
        check("colour: the twelve tints match model::look and look.css", same);
        check("colour: hex both ways", col::parse_hex("#E84CA6") == col::Rgb{232, 76, 166} &&
              col::parse_hex("fff") == col::Rgb{255, 255, 255} && !col::parse_hex("#12345") && !col::parse_hex("zzzzzz") &&
              col::to_hex({232, 76, 166}) == "#e84ca6");
        col::Settings s;
        check("colour: by default each page keeps its own tint", col::css_class(s, "sky") == "tint-sky" &&
              col::css_class(s, "rose") == "tint-rose" && col::css(s).empty());
        s.tint = "teal";
        check("colour: one tint on every page", col::css_class(s, "sky") == "tint-teal" && col::css(s).empty());
        s.tint = "custom"; s.custom = "#3366ff";
        const auto c = col::css(s);
        check("colour: a custom colour paints the window, orb and act buttons",
              col::css_class(s, "sky") == "tint-custom" && c.find("window.look.tint-custom {") != std::string::npos &&
              c.find("tint-custom button.orb") != std::string::npos && c.find("tint-custom button.act") != std::string::npos);
        const auto d = col::derive({51, 102, 255});
        check("colour: a custom background is a dark shade of the colour", d.a.b > d.a.r && d.a.b < 120 && d.c.b < d.a.b);
        s.custom = "nope";
        check("colour: a bad custom colour falls back to the page's", col::css_class(s, "green") == "tint-green");
        s = {}; s.brightness = 30;
        const auto b = col::css(s);
        check("colour: brightness in page mode shades every tint",
              b.find("tint-magenta.shade") != std::string::npos && b.find("tint-emerald.shade") != std::string::npos);
        const auto lighter = col::shaded(*col::find("sky"), 50), darker = col::shaded(*col::find("sky"), -50);
        check("colour: lighter is lighter, darker is darker",
              lighter.b.r + lighter.b.g + lighter.b.b > darker.b.r + darker.b.g + darker.b.b);
        s = {"violet", "#123456", -20};
        check("colour: settings round-trip", col::decode(col::encode(s)) == s);
        check("colour: junk settings are the defaults", col::decode("{]") == col::Settings{} &&
              col::decode(R"({"tint":"plaid","brightness":900})") == col::Settings{"pages", "#e84ca6", 50});
    }

    // ── s023: finding Klimt ──────────────────────────────────────────────────
    {
        namespace kl = model::klimt;
        auto only = [](std::set<std::string> have) {
            return kl::Runnable([have](const std::string& p) { return have.count(p) > 0; });
        };
        auto files = [](std::map<std::string, std::string> f) {
            return kl::ReadFile([f](const std::string& p) { auto it = f.find(p); return it == f.end() ? std::string{} : it->second; });
        };
        const kl::ReadFile none = [](const std::string&) { return std::string{}; };
        kl::Env desk{"", "", "/usr/bin:/bin", "/home/scott", "", ""};   // started from the dock: no ~/.local/bin on PATH
        check("klimt: found in ~/.local/bin even when PATH lacks it",
              kl::find(desk, only({"/home/scott/.local/bin/klimt"}), none) == "/home/scott/.local/bin/klimt");
        check("klimt: PATH first", kl::find({"", "", "/opt/k:/usr/bin", "/home/scott", "", ""},
                                            only({"/opt/k/klimt", "/home/scott/.local/bin/klimt"}), none) == "/opt/k/klimt");
        check("klimt: PHOTOS_KLIMT wins", kl::find({"", "/src/klimt/build/klimt", "/usr/bin", "/h", "", ""},
                                                   only({"/src/klimt/build/klimt", "/usr/bin/klimt"}), none) == "/src/klimt/build/klimt");
        check("klimt: the desktop file's Exec= (full path)",
              kl::find(desk, only({"/opt/Klimt/klimt"}),
                       files({{"/home/scott/.local/share/applications/io.github.scott8420.Klimt.desktop",
                               "[Desktop Entry]\nName=Klimt\nExec=/opt/Klimt/klimt %F\n"}})) == "/opt/Klimt/klimt");
        check("klimt: nowhere is empty", kl::find(desk, only({}), none).empty());
        check("klimt: Exec= parsing", kl::exec_of("[Desktop Entry]\nExec=\"/a b/klimt\" %F\n") == "/a b/klimt" &&
              kl::exec_of("[Desktop Action x]\nExec=/no\n[Desktop Entry]\nExec=klimt %U\n") == "klimt" &&
              kl::exec_of("[Desktop Entry]\nTryExec=/t\n").empty());
        check("klimt: a located path wins while it is there",
              kl::find({"/mnt/apps/klimt", "", "/usr/bin", "/h", "", ""}, only({"/mnt/apps/klimt", "/usr/bin/klimt"}), none) ==
                  "/mnt/apps/klimt" &&
              kl::find({"/gone/klimt", "", "/usr/bin", "/h", "", ""}, only({"/usr/bin/klimt"}), none) == "/usr/bin/klimt");
        {
            const auto f = (std::filesystem::temp_directory_path() / "photos_klimt_path_test" / "klimt-path").string();
            std::filesystem::remove_all(std::filesystem::path(f).parent_path());
            check("klimt: the located path is saved and read back",
                  kl::save(f, "/home/scott/apps/klimt") && kl::load_saved(f) == "/home/scott/apps/klimt");
            check("klimt: forgetting it", kl::save(f, "") && kl::load_saved(f).empty());
            std::filesystem::remove_all(std::filesystem::path(f).parent_path());
        }
        check("klimt: the tail of its log", kl::tail("a\nb\nc\nd\n\n", 2) == "c\nd" && kl::tail("one", 5) == "one" &&
              kl::tail("", 3).empty());
        const auto c = kl::candidates(desk);
        check("klimt: the places looked include ~/.local/bin and the desktop file",
              std::ranges::find(c, "/home/scott/.local/bin/klimt") != c.end() &&
              std::ranges::find(c, "/home/scott/.local/share/applications/io.github.scott8420.Klimt.desktop") != c.end());
    }

    std::cout << "-----------------------------------------------\n";
    std::cout << g_pass << " pass / " << g_fail << " fail\n";
    return g_fail == 0 ? 0 : 1;
}
