#include "model/Search.hpp"
#include "model/Geo.hpp"

#include <algorithm>
#include <map>

// model/Search.cpp -- the search box's query and the timeline. See the header.

namespace photos::model::search {

namespace {

const char* kMonths[] = {"january", "february", "march", "april", "may", "june",
                         "july", "august", "september", "october", "november", "december"};

bool has(std::string_view hay, std::string_view needle) {
    return lower(hay).find(needle) != std::string::npos;
}

// "june" / "jun" -> 6; 0 when not a month name.
int month_of(std::string_view w) {
    if (w.size() < 3) return 0;
    for (int i = 0; i < 12; ++i)
        if (std::string_view(kMonths[i]).starts_with(w)) return i + 1;
    return 0;
}

// The text a plain word is looked for in, lower-cased once per photo.
std::string haystack(const Photo& p) {
    std::string h;
    auto add = [&](std::string_view s) { if (!s.empty()) { h += lower(s); h += '\n'; } };
    add(p.name); add(p.title); add(p.description); add(p.place); add(p.author); add(p.copyright);
    for (const auto& t : p.tags) add(t);
    add(p.exif.camera); add(p.exif.lens);
    const auto slash = p.folder.find_last_of('/');
    add(slash == std::string::npos ? p.folder : p.folder.substr(slash + 1));
    add(p.taken);
    if (p.taken.size() >= 7) {
        const int m = (p.taken[5] - '0') * 10 + (p.taken[6] - '0');
        if (m >= 1 && m <= 12) add(kMonths[m - 1]);
    }
    return h;
}

bool one(const Term& t, const Photo& p, const std::string& hay) {
    const auto& v = t.value;
    if (t.key.empty()) return hay.find(v) != std::string::npos;
    if (t.key == "camera") return has(p.exif.camera, v);
    if (t.key == "lens")   return has(p.exif.lens, v);
    if (t.key == "place")  return has(p.place, v);
    if (t.key == "name")   return has(p.name, v);
    if (t.key == "in") {
        const auto slash = p.folder.find_last_of('/');
        return has(slash == std::string::npos ? p.folder : p.folder.substr(slash + 1), v);
    }
    if (t.key == "tag")
        return std::any_of(p.tags.begin(), p.tags.end(), [&](const auto& s) { return lower(s) == v; });
    if (t.key == "year")  return p.taken.starts_with(v);
    if (t.key == "month") {
        if (const int m = month_of(v)) {
            if (p.taken.size() < 7) return false;
            return (p.taken[5] - '0') * 10 + (p.taken[6] - '0') == m;
        }
        return p.taken.starts_with(v);
    }
    // Dates by prefix: after:2024-05 keeps May 2024 on; before:2024-07 keeps
    // June 2024 back. An undated photo is neither before nor after anything.
    if (t.key == "after")  return !p.taken.empty() && p.taken.substr(0, std::min(p.taken.size(), v.size())) >= v;
    if (t.key == "before") return !p.taken.empty() && p.taken.substr(0, std::min(p.taken.size(), v.size())) < v;
    if (t.key == "has") {   // s015: has:gps (has:location), has:title, has:tags, has:place
        if (v == "gps" || v == "location") return geo::located(p);
        if (v == "title") return !p.title.empty();
        if (v == "tags" || v == "tag") return !p.tags.empty();
        if (v == "place") return !p.place.empty();
        if (v == "description") return !p.description.empty();
        return false;
    }
    if (t.key == "stars") {
        int n = 0;
        for (char c : v) if (c >= '0' && c <= '9') n = n * 10 + (c - '0');
        return p.rating >= std::clamp(n, 1, 5);
    }
    return hay.find(v) != std::string::npos;
}

}  // namespace

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

const std::vector<std::string>& keys() {
    static const std::vector<std::string> k = {"camera", "lens", "tag", "place", "in", "name",
                                               "year", "month", "after", "before", "stars", "has"};
    return k;
}

Query parse(std::string_view text) {
    Query q;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n')) ++i;
        if (i >= text.size()) break;
        Term t;
        if (text[i] == '-' && i + 1 < text.size() && text[i + 1] != ' ') { t.negate = true; ++i; }
        std::string word;
        bool quoted = false;
        while (i < text.size()) {
            const char c = text[i];
            if (c == '"') { quoted = !quoted; ++i; continue; }
            if (!quoted && (c == ' ' || c == '\t' || c == '\n')) break;
            word += c;
            ++i;
        }
        if (word.empty()) continue;
        if (word[0] == '#' && word.size() > 1) {
            t.key = "tag";
            t.value = lower(word.substr(1));
        } else if (const auto colon = word.find(':'); colon != std::string::npos && colon > 0 &&
                                                       colon + 1 < word.size()) {
            const auto key = lower(word.substr(0, colon));
            const auto& k = keys();
            const bool known = std::find(k.begin(), k.end(), key) != k.end() || key == "folder" || key == "date";
            if (known) {
                t.key = key == "folder" ? "in" : key == "date" ? "month" : key;
                t.value = lower(word.substr(colon + 1));
            } else {
                q.unknown.push_back(key);
                t.value = lower(word);
            }
        } else {
            t.value = lower(word);
        }
        q.terms.push_back(std::move(t));
    }
    return q;
}

bool matches(const Query& q, const Photo& p) {
    if (q.terms.empty()) return true;
    const auto hay = haystack(p);
    for (const auto& t : q.terms)
        if (one(t, p, hay) == t.negate) return false;
    return true;
}

}  // namespace photos::model::search

namespace photos::model::timeline {

std::string month_name(int m) {
    static const char* names[] = {"January", "February", "March", "April", "May", "June",
                                  "July", "August", "September", "October", "November", "December"};
    return m >= 1 && m <= 12 ? names[m - 1] : "";
}

bool dated(const Photo& p) {
    return p.taken.size() >= 7 && !month_name((p.taken[5] - '0') * 10 + (p.taken[6] - '0')).empty();
}

bool in(const Photo& p, std::string_view key) {
    if (key.empty()) return true;
    if (key == kUndated) return !dated(p);
    return p.taken.starts_with(key);
}

std::string label(std::string_view key) {
    if (key.empty() || key == kUndated) return "Undated";
    if (key.size() >= 7) {
        const int m = (key[5] - '0') * 10 + (key[6] - '0');
        const auto name = month_name(m);
        if (!name.empty()) return name + " " + std::string(key.substr(0, 4));
    }
    return std::string(key);
}

std::vector<Year> group(const std::vector<const Photo*>& photos) {
    auto sorted = photos;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const Photo* a, const Photo* b) { return a->taken > b->taken; });
    std::vector<Year> out;
    Year undated;   // last, whatever its size
    Month undated_m{std::string(kUndated), "Undated", 0, {}};
    for (const auto* p : sorted) {
        if (!dated(*p)) {
            ++undated.count;
            ++undated_m.count;
            if (undated_m.cover_ids.size() < 4) undated_m.cover_ids.push_back(p->id);
            continue;
        }
        const auto y = p->taken.substr(0, 4), m = p->taken.substr(0, 7);
        if (out.empty() || out.back().year != y) out.push_back({y, 0, {}});
        auto& year = out.back();
        ++year.count;
        if (year.months.empty() || year.months.back().key != m) year.months.push_back({m, label(m), 0, {}});
        auto& month = year.months.back();
        ++month.count;
        if (month.cover_ids.size() < 4) month.cover_ids.push_back(p->id);
    }
    if (undated.count) {
        undated.months.push_back(std::move(undated_m));
        out.push_back(std::move(undated));
    }
    return out;
}

}  // namespace photos::model::timeline
