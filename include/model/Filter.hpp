#pragma once
// model::Filter -- s009. Which of the photos the grid shows: by rating
// (at least N stars, unrated only, rejected only) and by tag. GTK-free.
//
// The folder is NOT here: All photos already narrows to one folder (the
// chip). The filter narrows what that leaves, in the same order. Filtering
// is a VIEW, not an edit: no journal step, nothing written. The viewer walks
// what the grid shows, so a filter narrows the viewer and the slideshow too.

#include "model/Library.hpp"
#include "model/Geo.hpp"

#include <optional>

#include <string>
#include <vector>

namespace photos::model {

struct Filter {
    enum class Rating {
        Any,          // every photo
        AtLeast,      // stars >= min_stars (1..5)
        Unrated,      // 0 stars, not rejected
        Rejected,     // rejected only
        NotRejected,  // everything but the rejects
    };
    Rating rating = Rating::Any;
    int    min_stars = 1;
    std::string tag;   // "" = any tag (or none)
    // s014: what is typed in the search box (model/Search.hpp) and a year /
    // month picked on the Timeline ("2024", "2024-06", "undated"; "" = any).
    std::string query;
    std::string when;
    // s015: a pin clicked on the Map -- the box around its photos, and what
    // the line under the title calls it ("Near Vik, Iceland").
    std::optional<geo::Area> area;
    std::string area_label;

    bool active() const {
        return rating != Rating::Any || !tag.empty() || !query.empty() || !when.empty() || area.has_value();
    }
    bool matches(const Photo& p) const;
    // The photos of `folder` ("" = all) that pass, newest first.
    std::vector<const Photo*> apply(const Library& lib, std::string_view folder) const;
    // "June 2024 · “beach” · ★★★ and up · #beach" / "" when not active.
    std::string describe() const;
    bool operator==(const Filter&) const = default;
};

// The rating choices the filter bar offers, in order, with their labels.
struct RatingChoice { Filter::Rating rating; int min_stars; std::string label; };
const std::vector<RatingChoice>& rating_choices();

// Every tag carried by the photos of `folder`, with how many carry it, by tag.
struct TagUse { std::string tag; int count = 0; };
std::vector<TagUse> tags_in(const Library& lib, std::string_view folder);

// "★★★☆☆" for 3; "✕" for rejected; "" for 0.
std::string stars_text(int rating);

}  // namespace photos::model
