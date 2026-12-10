#include "model/Filter.hpp"
#include "model/Metadata.hpp"
#include "model/Search.hpp"

#include <algorithm>
#include <map>

// model/Filter.cpp -- what the grid shows. See the header.

namespace photos::model {

bool Filter::matches(const Photo& p) const {
    switch (rating) {
    case Rating::Any: break;
    case Rating::AtLeast:     if (p.rating < min_stars) return false; break;
    case Rating::Unrated:     if (p.rating != 0) return false; break;
    case Rating::Rejected:    if (p.rating != meta::kRejected) return false; break;
    case Rating::NotRejected: if (p.rating == meta::kRejected) return false; break;
    }
    if (!tag.empty() && std::find(p.tags.begin(), p.tags.end(), tag) == p.tags.end()) return false;
    if (!timeline::in(p, when)) return false;
    if (area && !(geo::located(p) && area->contains(p.exif.lat, p.exif.lon))) return false;
    if (!query.empty() && !search::matches(search::parse(query), p)) return false;
    return true;
}

std::vector<const Photo*> Filter::apply(const Library& lib, std::string_view folder) const {
    // The query is parsed once, not per photo.
    Filter rest = *this;
    rest.query.clear();
    const auto q = search::parse(query);
    std::vector<const Photo*> out;
    for (const auto* p : lib.in_folder(folder))
        if (rest.matches(*p) && search::matches(q, *p)) out.push_back(p);
    return out;
}

const std::vector<RatingChoice>& rating_choices() {
    static const std::vector<RatingChoice> c = {
        {Filter::Rating::Any, 1, "All ratings"},
        {Filter::Rating::NotRejected, 1, "All but rejected"},
        {Filter::Rating::AtLeast, 1, "★ and up"},
        {Filter::Rating::AtLeast, 2, "★★ and up"},
        {Filter::Rating::AtLeast, 3, "★★★ and up"},
        {Filter::Rating::AtLeast, 4, "★★★★ and up"},
        {Filter::Rating::AtLeast, 5, "★★★★★"},
        {Filter::Rating::Unrated, 1, "Not rated"},
        {Filter::Rating::Rejected, 1, "Rejected"},
    };
    return c;
}

std::string Filter::describe() const {
    std::string out;
    auto add = [&](const std::string& s) {
        if (s.empty()) return;
        if (!out.empty()) out += "  ·  ";
        out += s;
    };
    if (area) add(area_label.empty() ? std::string("On the map") : area_label);
    if (!when.empty()) add(timeline::label(when));
    if (!query.empty()) add("\u201c" + query + "\u201d");
    if (rating != Rating::Any)
        for (const auto& c : rating_choices())
            if (c.rating == rating && (rating != Rating::AtLeast || c.min_stars == min_stars)) add(c.label);
    if (!tag.empty()) add("#" + tag);
    return out;
}

std::vector<TagUse> tags_in(const Library& lib, std::string_view folder) {
    std::map<std::string, int> n;
    for (const auto* p : lib.in_folder(folder))
        for (const auto& t : p->tags) ++n[t];
    std::vector<TagUse> out;
    for (const auto& [t, c] : n) out.push_back({t, c});
    return out;
}

std::string stars_text(int rating) {
    if (rating == meta::kRejected) return "✕";
    std::string s;
    for (int i = 0; i < rating && i < 5; ++i) s += "★";
    return s;
}

}  // namespace photos::model
