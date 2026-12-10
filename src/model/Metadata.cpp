#include "model/Metadata.hpp"

#include "json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

// model/Metadata.cpp -- the drawer's summary, its verbs, and the edits file.
// No GTK.

namespace photos::model::meta {

namespace {

std::string& slot(PhotoMeta& m, Field f) {
    switch (f) {
        case Field::Title:       return m.title;
        case Field::Description: return m.description;
        case Field::Taken:       return m.taken;
        case Field::Place:       return m.place;
        case Field::Author:      return m.author;
        case Field::Copyright:   return m.copyright;
    }
    return m.title;
}

const std::string& slot(const Photo& p, Field f) {
    switch (f) {
        case Field::Title:       return p.title;
        case Field::Description: return p.description;
        case Field::Taken:       return p.taken;
        case Field::Place:       return p.place;
        case Field::Author:      return p.author;
        case Field::Copyright:   return p.copyright;
    }
    return p.title;
}

const char* field_label(Field f) {
    switch (f) {
        case Field::Title:       return "Title";
        case Field::Description: return "Description";
        case Field::Taken:       return "Date";
        case Field::Place:       return "Place";
        case Field::Author:      return "Author";
        case Field::Copyright:   return "Copyright";
    }
    return "";
}

// "Edit Title" / "Edit Title of 3 photos" -- what the Undo menu says.
std::string label(const std::string& what, std::size_t n) {
    return n == 1 ? what : what + " of " + std::to_string(n) + " photos";
}

std::string in_quotes(const std::string& s) { return "“" + s + "”"; }

// The ids that name a photo, once each, in the order given.
Ids real(const Library& lib, const Ids& ids) {
    Ids out;
    std::set<std::string> seen;
    for (const auto& id : ids)
        if (lib.find(id) && seen.insert(id).second) out.push_back(id);
    return out;
}

// Run `edit` on each photo's meta as one step.
template <class Edit>
bool each(PhotoJournal& j, Library& lib, const Ids& ids, const std::string& lbl, Edit edit) {
    const Ids ok = real(lib, ids);
    if (ok.empty()) return false;
    return j.run(lbl, ok, [&] {
        for (const auto& id : ok) {
            auto m = lib.get(id);
            if (!m) continue;
            edit(*m);
            lib.put(id, m);
        }
    });
}

std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return std::string(s.substr(a, b - a));
}

std::string fmt_aperture(double f) {
    char buf[16];
    if (f == int(f)) std::snprintf(buf, sizeof buf, "f/%d", int(f));
    else             std::snprintf(buf, sizeof buf, "f/%.1f", f);
    return buf;
}

}  // namespace

const char* field_name(Field f) {
    switch (f) {
        case Field::Title:       return "title";
        case Field::Description: return "description";
        case Field::Taken:       return "taken";
        case Field::Place:       return "place";
        case Field::Author:      return "author";
        case Field::Copyright:   return "copyright";
    }
    return "";
}

const Shown& Summary::field(Field f) const {
    switch (f) {
        case Field::Title:       return title;
        case Field::Description: return description;
        case Field::Taken:       return taken;
        case Field::Place:       return place;
        case Field::Author:      return author;
        case Field::Copyright:   return copyright;
    }
    return title;
}

// ── rules ───────────────────────────────────────────────────────────────────

bool valid_taken(std::string_view s) {
    if (s.size() != 16) return false;
    for (std::size_t i = 0; i < 16; ++i) {
        const char c = s[i];
        if (i == 4 || i == 7) { if (c != '-') return false; continue; }
        if (i == 10)          { if (c != ' ') return false; continue; }
        if (i == 13)          { if (c != ':') return false; continue; }
        if (!std::isdigit((unsigned char)c)) return false;
    }
    auto num = [&](int at, int n) { int v = 0; for (int i = 0; i < n; ++i) v = v * 10 + (s[at + i] - '0'); return v; };
    const int y = num(0, 4), mo = num(5, 2), d = num(8, 2), h = num(11, 2), mi = num(14, 2);
    static const int kDays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (y < 1826 || mo < 1 || mo > 12 || d < 1 || h > 23 || mi > 59) return false;
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    const int days = (mo == 2 && !leap) ? 28 : kDays[mo - 1];
    return d <= days;
}

std::string normalize_tag(std::string_view s) {
    std::string out;
    bool space = false;
    for (char c : trim(s)) {
        if (std::isspace((unsigned char)c)) { space = true; continue; }
        if (space && !out.empty()) out += ' ';
        space = false;
        out += char(std::tolower((unsigned char)c));
    }
    return out;
}

std::vector<std::string> split_tags(std::string_view s) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (at <= s.size()) {
        const auto comma = s.find(',', at);
        const auto end = comma == std::string_view::npos ? s.size() : comma;
        const auto t = normalize_tag(s.substr(at, end - at));
        if (!t.empty() && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
        if (comma == std::string_view::npos) break;
        at = comma + 1;
    }
    return out;
}

std::string human_bytes(long long b) {
    char buf[32];
    if (b >= 1'000'000) std::snprintf(buf, sizeof buf, "%.1f MB", b / 1'000'000.0);
    else if (b >= 1'000) std::snprintf(buf, sizeof buf, "%lld KB", (b + 500) / 1000);
    else std::snprintf(buf, sizeof buf, "%lld bytes", b);
    return buf;
}

std::string depth_text(const Exif& x) {
    if (x.bits <= 0) return {};
    std::string out = std::to_string(x.bits) + (x.bits == 1 ? " bit" : " bits") + " per channel";
    if (x.channels > 0) {
        const int total = x.bits * x.channels;
        out += "  \u00B7  " + std::to_string(total) + "-bit";
        if (!x.colour.empty()) out += " " + x.colour;
    }
    return out;
}

std::string gps_text(const Exif& x) {
    if (!x.has_gps) return {};
    char buf[96];
    std::snprintf(buf, sizeof buf, "%.4f\u00B0 %c, %.4f\u00B0 %c", std::abs(x.lat), x.lat >= 0 ? 'N' : 'S',
                  std::abs(x.lon), x.lon >= 0 ? 'E' : 'W');
    std::string out = buf;
    if (x.alt != 0) out += "  \u00B7  " + std::to_string(int(std::lround(x.alt))) + " m";
    return out;
}

// ── what the drawer shows ───────────────────────────────────────────────────

Summary summarize(const Library& lib, const Ids& ids_in) {
    Summary s;
    std::vector<const Photo*> ps;
    for (const auto& id : real(lib, ids_in)) ps.push_back(lib.find(id));
    s.count = int(ps.size());
    if (ps.empty()) return s;

    const Photo& first = *ps.front();
    for (Field f : {Field::Title, Field::Description, Field::Taken, Field::Place, Field::Author,
                    Field::Copyright}) {
        Shown sh{slot(first, f), false};
        for (const auto* p : ps)
            if (slot(*p, f) != sh.value) { sh = {"", true}; break; }
        switch (f) {
            case Field::Title:       s.title = sh; break;
            case Field::Description: s.description = sh; break;
            case Field::Taken:       s.taken = sh; break;
            case Field::Place:       s.place = sh; break;
            case Field::Author:      s.author = sh; break;
            case Field::Copyright:   s.copyright = sh; break;
        }
    }
    s.rating = first.rating;
    for (const auto* p : ps)
        if (p->rating != first.rating) { s.rating = 0; s.rating_mixed = true; break; }

    std::map<std::string, int> tags;
    for (const auto* p : ps) for (const auto& t : p->tags) ++tags[t];
    for (const auto& [t, n] : tags) s.tags.push_back({t, n});

    long long bytes = 0;
    std::set<std::string> folders, cameras;
    std::string lo = first.taken, hi = first.taken;
    for (const auto* p : ps) {
        bytes += p->exif.bytes;
        folders.insert(p->folder);
        cameras.insert(p->exif.camera);
        lo = std::min(lo, p->taken);
        hi = std::max(hi, p->taken);
    }

    auto put = [](auto& rows, const char* k, const std::string& v) {
        if (!v.empty()) rows.emplace_back(k, v);
    };
    if (ps.size() == 1) {
        const Photo& p = first;
        const Exif& x = p.exif;
        s.heading = p.title.empty() ? p.name : p.title;
        s.subheading = pretty_date(p.taken) + "  \u00B7  " + folder_name(p.folder);
        // The file and its pixels.
        put(s.facts, "File", p.name);
        put(s.facts, "Format", x.format);
        if (p.width > 0 && p.height > 0) {
            char mp[64];
            std::snprintf(mp, sizeof mp, "%d \u00D7 %d px  \u00B7  %.1f MP", p.width, p.height,
                          p.width * double(p.height) / 1e6);
            s.facts.emplace_back("Pixel size", mp);
        }
        put(s.facts, "Bit depth", depth_text(x));
        std::string col = x.colour;
        if (!x.colour_space.empty()) col += (col.empty() ? "" : "  \u00B7  ") + x.colour_space;
        put(s.facts, "Colour", col);
        if (x.dpi > 0) put(s.facts, "Resolution", std::to_string(x.dpi) + " dpi");
        if (x.bytes > 0) put(s.facts, "File size", human_bytes(x.bytes));
        put(s.facts, "Modified", x.modified.empty() ? std::string{} : pretty_date(x.modified) + "  " +
                                                                    x.modified.substr(std::min<std::size_t>(11, x.modified.size())));
        put(s.facts, "Folder", folder_name(p.folder));
        put(s.facts, "Path", p.path);
        put(s.facts, "Sidecar", x.sidecar.empty() ? std::string{} :
                                 folder_name(x.sidecar) + (x.sidecar_ours ? "  (Photos)" : "  (another app)"));
        // What the camera wrote.
        put(s.camera, "Camera", x.camera);
        put(s.camera, "Lens", x.lens);
        std::string exp;
        auto add = [&](const std::string& part) {
            if (part.empty()) return;
            if (!exp.empty()) exp += "  \u00B7  ";
            exp += part;
        };
        if (x.aperture > 0) add(fmt_aperture(x.aperture));
        if (!x.shutter.empty()) add(x.shutter.find('s') == std::string::npos ? x.shutter + " s" : x.shutter);
        if (x.iso > 0) add("ISO " + std::to_string(x.iso));
        put(s.camera, "Exposure", exp);
        put(s.camera, "Exposure bias", x.exposure_bias);
        put(s.camera, "Program", x.program);
        put(s.camera, "Metering", x.metering);
        if (x.focal_mm > 0)
            put(s.camera, "Focal length", std::to_string(x.focal_mm) + " mm" +
                (x.focal_35 > 0 && x.focal_35 != x.focal_mm ? "  (" + std::to_string(x.focal_35) + " mm in 35 mm)" : ""));
        put(s.camera, "Flash", x.flash);
        put(s.camera, "White balance", x.white_balance);
        if (x.orientation > 1) put(s.camera, "Orientation", x.orientation >= 5 ? "Turned a quarter" : "Rotated / flipped");
        put(s.camera, "GPS", gps_text(x));
        put(s.camera, "Software", x.software);
    } else {
        s.heading = std::to_string(ps.size()) + " photos";
        s.subheading = lo.substr(0, 10) == hi.substr(0, 10)
                           ? pretty_date(lo)
                           : pretty_date(lo) + "  \u2013  " + pretty_date(hi);
        s.facts.emplace_back("Selected", std::to_string(ps.size()) + " photos");
        s.facts.emplace_back("Folders", folders.size() == 1 ? folder_name(*folders.begin())
                                                            : std::to_string(folders.size()) + " folders");
        s.facts.emplace_back("Total size", human_bytes(bytes));
        // Shared or "N kinds" -- one rule for each column of the pixels.
        auto same = [&](const char* k, auto get, const char* many) {
            std::set<std::string> vals;
            for (const auto* p : ps) vals.insert(get(*p));
            if (vals.size() == 1) { if (!vals.begin()->empty()) s.facts.emplace_back(k, *vals.begin()); }
            else s.facts.emplace_back(k, std::to_string(vals.size()) + " " + many);
        };
        same("Format", [](const Photo& p) { return p.exif.format; }, "formats");
        same("Bit depth", [](const Photo& p) { return depth_text(p.exif); }, "depths");
        same("Pixel size", [](const Photo& p) {
            return p.width > 0 ? std::to_string(p.width) + " \u00D7 " + std::to_string(p.height) + " px" : std::string{};
        }, "sizes");
        std::string cam = *cameras.begin();
        if (cameras.size() > 1) cam = std::to_string(cameras.size()) + " cameras";
        else if (cam.empty())   cam = "None";
        s.camera.emplace_back("Camera", cam);
        int gps = 0;
        for (const auto* p : ps) gps += p->exif.has_gps;
        if (gps) s.camera.emplace_back("GPS", std::to_string(gps) + " of " + std::to_string(ps.size()) + " located");
    }
    return s;
}

// ── the verbs ───────────────────────────────────────────────────────────────

bool set_field(PhotoJournal& j, Library& lib, const Ids& ids, Field f, const std::string& value) {
    std::string v = (f == Field::Description) ? value : trim(value);
    if (f == Field::Taken && !valid_taken(v)) return false;   // a date is never blanked
    const Ids ok = real(lib, ids);
    return each(j, lib, ids, label(std::string("Edit ") + field_label(f), ok.size()),
                [&](PhotoMeta& m) { slot(m, f) = v; });
}

bool set_rating(PhotoJournal& j, Library& lib, const Ids& ids, int rating) {
    rating = std::clamp(rating, kRejected, 5);   // s009: -1 = rejected (XMP's own meaning)
    const Ids ok = real(lib, ids);
    const std::string what = rating == kRejected ? std::string("Reject")
                           : rating == 0 ? std::string("Clear rating")
                                         : "Rate " + std::to_string(rating) + (rating == 1 ? " star" : " stars");
    return each(j, lib, ids, label(what, ok.size()), [&](PhotoMeta& m) { m.rating = rating; });
}

bool add_tags(PhotoJournal& j, Library& lib, const Ids& ids, const std::vector<std::string>& in) {
    std::vector<std::string> tags;
    for (const auto& t : in) {
        const auto n = normalize_tag(t);
        if (!n.empty() && std::find(tags.begin(), tags.end(), n) == tags.end()) tags.push_back(n);
    }
    if (tags.empty()) return false;
    const Ids ok = real(lib, ids);
    const std::string what = tags.size() == 1 ? "Add tag " + in_quotes(tags[0])
                                              : "Add " + std::to_string(tags.size()) + " tags";
    return each(j, lib, ids, label(what, ok.size()), [&](PhotoMeta& m) {
        for (const auto& t : tags)
            if (std::find(m.tags.begin(), m.tags.end(), t) == m.tags.end()) m.tags.push_back(t);
        std::sort(m.tags.begin(), m.tags.end());
    });
}

bool remove_tag(PhotoJournal& j, Library& lib, const Ids& ids, const std::string& tag) {
    const auto t = normalize_tag(tag);
    if (t.empty()) return false;
    const Ids ok = real(lib, ids);
    return each(j, lib, ids, label("Remove tag " + in_quotes(t), ok.size()), [&](PhotoMeta& m) {
        m.tags.erase(std::remove(m.tags.begin(), m.tags.end(), t), m.tags.end());
    });
}

bool set_develop(PhotoJournal& j, Library& lib, const Ids& ids, const develop::Develop& d) {
    const auto c = develop::clamped(d);
    const Ids ok = real(lib, ids);
    return each(j, lib, ids, label(c.identity() ? "Reset edit" : "Edit photo", ok.size()),
                [&](PhotoMeta& m) { m.develop = c; });
}

bool rotate(PhotoJournal& j, Library& lib, const Ids& ids, int quarter_turns) {
    if (quarter_turns % 4 == 0) return false;
    const Ids ok = real(lib, ids);
    const bool left = quarter_turns < 0;
    return each(j, lib, ids, label(left ? "Rotate left" : "Rotate right", ok.size()), [&](PhotoMeta& m) {
        auto d = m.develop;
        d.turns += quarter_turns;
        // The crop box turns with the picture.
        const int steps = ((quarter_turns % 4) + 4) % 4;
        for (int i = 0; i < steps; ++i) {   // one quarter clockwise: (x, y, w, h) -> (1-y-h, x, h, w)
            const double x = d.crop_x, y = d.crop_y, w = d.crop_w, h = d.crop_h;
            d.crop_x = 1 - y - h; d.crop_y = x; d.crop_w = h; d.crop_h = w;
        }
        m.develop = develop::clamped(d);
    });
}

bool reset_develop(PhotoJournal& j, Library& lib, const Ids& ids) {
    return set_develop(j, lib, ids, {});
}

bool keep_only(PhotoJournal& j, Library& lib, const std::string& keep, const Ids& others_in) {
    Ids others;
    for (const auto& id : real(lib, others_in)) if (id != keep) others.push_back(id);
    if (!lib.find(keep) && others.empty()) return false;
    Ids all = others;
    if (lib.find(keep)) all.insert(all.begin(), keep);
    return j.run("Keep 1, reject " + std::to_string(others.size()), all, [&] {
        if (auto m = lib.get(keep)) {
            if (m->rating <= 0) { m->rating = 1; lib.put(keep, m); }
        }
        for (const auto& id : others)
            if (auto m = lib.get(id)) { m->rating = kRejected; lib.put(id, m); }
    });
}

bool revert(PhotoJournal& j, Library& lib, const Ids& ids) {
    const Ids ok = real(lib, ids);
    if (ok.empty()) return false;
    return j.run(label("Revert", ok.size()), ok, [&] {
        for (const auto& id : ok)
            if (auto o = lib.original(id)) lib.put(id, o);
    });
}

const std::vector<Verb>& verbs() {
    static const std::vector<Verb> v = {
        {"set title",       [](PhotoJournal& j, Library& l, const Ids& ids) { return set_field(j, l, ids, Field::Title, "A new title"); }},
        {"set description", [](PhotoJournal& j, Library& l, const Ids& ids) { return set_field(j, l, ids, Field::Description, "Two lines\nof words"); }},
        {"set taken",       [](PhotoJournal& j, Library& l, const Ids& ids) { return set_field(j, l, ids, Field::Taken, "2020-01-02 03:04"); }},
        {"set place",       [](PhotoJournal& j, Library& l, const Ids& ids) { return set_field(j, l, ids, Field::Place, "Somewhere"); }},
        {"set author",      [](PhotoJournal& j, Library& l, const Ids& ids) { return set_field(j, l, ids, Field::Author, "Someone"); }},
        {"set copyright",   [](PhotoJournal& j, Library& l, const Ids& ids) { return set_field(j, l, ids, Field::Copyright, "CC BY 4.0"); }},
        {"set rating",      [](PhotoJournal& j, Library& l, const Ids& ids) {
             const auto m = l.get(ids.front());
             return set_rating(j, l, ids, m && m->rating == 4 ? 2 : 4); }},
        {"reject",          [](PhotoJournal& j, Library& l, const Ids& ids) {   // s009
             const auto m = l.get(ids.front());
             return set_rating(j, l, ids, m && m->rating == kRejected ? 0 : kRejected); }},
        {"add tags",        [](PhotoJournal& j, Library& l, const Ids& ids) { return add_tags(j, l, ids, {"New Tag", "another"}); }},
        {"remove tag",      [](PhotoJournal& j, Library& l, const Ids& ids) {
             const auto m = l.get(ids.front());
             return m && !m->tags.empty() && remove_tag(j, l, ids, m->tags.front()); }},
        {"set develop",     [](PhotoJournal& j, Library& l, const Ids& ids) {   // s016
             develop::Develop d;
             d.exposure = 20; d.crop_w = 0.5; d.crop_x = 0.25;
             const auto m = l.get(ids.front());
             return set_develop(j, l, ids, m && m->develop == develop::clamped(d) ? develop::Develop{} : d); }},
        {"rotate",          [](PhotoJournal& j, Library& l, const Ids& ids) { return rotate(j, l, ids, 1); }},
        {"reset develop",   [](PhotoJournal& j, Library& l, const Ids& ids) {
             const auto m = l.get(ids.front());
             if (m && m->develop.identity()) return set_develop(j, l, ids, {.turns = 2});
             return reset_develop(j, l, ids); }},
        {"keep only",       [](PhotoJournal& j, Library& l, const Ids& ids) {   // s017
             // Toggle so a second run is a step too: flip which one is kept.
             const auto m = l.get(ids.front());
             const std::string keep = m && m->rating == kRejected && ids.size() > 1 ? ids.back() : ids.front();
             Ids rest;
             for (const auto& id : ids) if (id != keep) rest.push_back(id);
             if (rest.empty()) {   // one photo: reject / un-reject it instead
                 return set_rating(j, l, ids, m && m->rating == kRejected ? 0 : kRejected);
             }
             return keep_only(j, l, keep, rest); }},
        {"revert",          [](PhotoJournal& j, Library& l, const Ids& ids) {
             return revert(j, l, ids); }},
    };
    return v;
}

// ── the edits file ──────────────────────────────────────────────────────────

std::string edits_json(const Library& lib) {
    nlohmann::json root = nlohmann::json::object();
    root["version"] = 1;
    nlohmann::json photos = nlohmann::json::object();
    for (const auto& p : lib.photos()) {
        const auto o = lib.original(p.id);
        const auto m = meta_of(p);
        if (o && *o == m) continue;
        photos[p.path] = {{"title", m.title},   {"description", m.description},
                          {"taken", m.taken},   {"place", m.place},
                          {"author", m.author}, {"copyright", m.copyright}, {"tags", m.tags},
                          {"rating", m.rating}, {"develop", develop::to_text(m.develop)}};
    }
    root["photos"] = std::move(photos);
    return root.dump(2);
}

int apply_edits_json(Library& lib, const std::string& text) {
    nlohmann::json root;
    try { root = nlohmann::json::parse(text); } catch (...) { return 0; }
    if (!root.is_object() || !root.contains("photos") || !root["photos"].is_object()) return 0;
    std::map<std::string, std::string> by_path;
    for (const auto& p : lib.photos()) by_path[p.path] = p.id;

    // Read everything first, then write: a bad entry is skipped, not half-applied.
    std::vector<std::pair<std::string, PhotoMeta>> todo;
    for (const auto& [path, e] : root["photos"].items()) {
        auto it = by_path.find(path);
        if (it == by_path.end() || !e.is_object()) continue;
        auto m = lib.get(it->second);
        if (!m) continue;
        try {
            if (e.contains("title"))       m->title = e["title"].get<std::string>();
            if (e.contains("description")) m->description = e["description"].get<std::string>();
            if (e.contains("place"))       m->place = e["place"].get<std::string>();
            if (e.contains("author"))      m->author = e["author"].get<std::string>();
            if (e.contains("copyright"))   m->copyright = e["copyright"].get<std::string>();
            if (e.contains("taken")) {
                const auto t = e["taken"].get<std::string>();
                if (valid_taken(t)) m->taken = t;
            }
            if (e.contains("rating"))      m->rating = std::clamp(e["rating"].get<int>(), kRejected, 5);
            if (e.contains("develop"))   // s016
                if (auto d = develop::from_text(e["develop"].get<std::string>())) m->develop = *d;
            if (e.contains("tags")) {
                std::vector<std::string> tags;
                for (const auto& t : e["tags"]) {
                    const auto n = normalize_tag(t.get<std::string>());
                    if (!n.empty() && std::find(tags.begin(), tags.end(), n) == tags.end()) tags.push_back(n);
                }
                std::sort(tags.begin(), tags.end());
                m->tags = std::move(tags);
            }
        } catch (...) { continue; }
        todo.emplace_back(it->second, *m);
    }
    int changed = 0;
    Library::Loading loading(lib);
    for (const auto& [id, m] : todo) {
        if (lib.get(id) == m) continue;
        lib.put(id, m);
        ++changed;
    }
    lib.take_reordered();   // the first paint comes after this anyway
    return changed;
}

bool save_edits(const Library& lib, const std::string& path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << edits_json(lib) << '\n';
        if (!out.good()) return false;
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

int load_edits(Library& lib, const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return 0;
    std::stringstream ss;
    ss << in.rdbuf();
    return apply_edits_json(lib, ss.str());
}

}  // namespace photos::model::meta
