#pragma once
// model/Search -- s014. The search box and the timeline. GTK-free.
//
// SEARCH: what is typed becomes a Query -- words and `key:value` terms, all
// of which must hold (AND). A plain word is looked for, case-blind, in
// everything a person might remember about a photo: file name, title,
// description, place, author, copyright, tags, camera, lens, folder name,
// the date ("2024", "2024-06-14") and the month's name ("june", "jun").
//
//   beach                a word anywhere
//   "red door"           a phrase (quotes keep the words together)
//   -blurry              NOT this word
//   camera:fuji          lens:35   place:lisbon   tag:beach  (#beach too)
//   in:garden            the folder's name
//   name:IMG_20          the file name
//   year:2024            month:2024-06 (or month:june -- any year)
//   after:2024-05        before:2024-07-01   (dates by prefix, inclusive)
//   stars:3              three stars and up
//   has:gps              has a location (s015; also has:title, has:tags, has:place)
//
// Searching is a VIEW (like the s009 filter): no journal step, nothing written.
//
// TIMELINE: photos grouped by year and month, newest first, each month with
// its count and up to four cover photos -- what the Timeline page draws.

#include "model/Library.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace photos::model::search {

struct Term {
    std::string key;      // "" = a plain word; else camera, lens, tag, place, in, name, year, month, after, before, stars
    std::string value;    // lower-cased
    bool        negate = false;
};

struct Query {
    std::vector<Term> terms;
    std::vector<std::string> unknown;   // "colour:red" -- keys we do not know (searched as words)
    bool empty() const { return terms.empty(); }
};

Query parse(std::string_view text);
bool  matches(const Query& q, const Photo& p);

// Lower-case ASCII; other bytes (UTF-8) pass through untouched.
std::string lower(std::string_view s);
// The keys parse() knows, for the search box's tooltip and the selftest.
const std::vector<std::string>& keys();

}  // namespace photos::model::search

namespace photos::model::timeline {

// The key of the photos with no date (Month::key, Filter::when).
inline constexpr std::string_view kUndated = "undated";

struct Month {
    std::string key;                    // "2024-06" (kUndated = no date)
    std::string label;                  // "June 2024" / "Undated"
    int count = 0;
    std::vector<std::string> cover_ids; // up to four, newest first
};

struct Year {
    std::string year;                   // "2024" ("" = the undated ones)
    int count = 0;
    std::vector<Month> months;          // newest first
};

// The photos given (any order), grouped; newest year first, undated last.
std::vector<Year> group(const std::vector<const Photo*>& photos);

// A taken date with a real month in it.
bool dated(const Photo& p);
// Is `p` in the year / month `key` ("2024", "2024-06", kUndated; "" = all)?
bool in(const Photo& p, std::string_view key);
// "2024-06" -> "June 2024", "2024" -> "2024", kUndated / "" -> "Undated".
std::string label(std::string_view key);
// "June" for 6 ("" outside 1..12).
std::string month_name(int m);

}  // namespace photos::model::timeline
