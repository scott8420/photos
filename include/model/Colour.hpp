#pragma once
// model/Colour -- s022. The window colour as data (GTK-free), patterned on
// Scott's pmgr (core/Colour, its s008 + s055).
//
// By default every Photos page has its own colour (the Rouster look: All
// photos magenta, Timeline sky, Map green, Duplicates rose, ...). Scott can
// instead pick one of the twelve tints for every page, or any colour of his
// own, and make the background lighter or darker. A custom colour becomes a
// generated rule for window.look.tint-custom (the window, the orb and the act
// buttons) whose dark stops share the colour's hue; brightness becomes a
// generated rule for window.look.tint-<name>.shade. The choice lives in
// ~/.config/photos/colours.json.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace photos::model::colour {

struct Rgb {
    int r = 0, g = 0, b = 0;   // 0..255
    bool operator==(const Rgb&) const = default;
};

// "#rrggbb" or "rrggbb" (any case); "#rgb" too. nullopt when it is not a colour.
std::optional<Rgb> parse_hex(std::string_view s);
std::string to_hex(Rgb c);   // "#rrggbb", lower case

// One tint: the accent glow and the three gradient stops, as look.css has them.
struct Tint {
    std::string name;
    Rgb accent;
    Rgb a, b, c;   // 0%, 55%, 100%
};

// The twelve built-in tints, in look.css order (= model::look::tints()).
const std::vector<Tint>& builtin();
const Tint* find(std::string_view name);

// A tint made from any colour: the accent is the colour itself, the stops are
// dark shades of its hue (the same lightness the built-ins use).
Tint derive(Rgb accent);

// "pages" = each page its own tint (the default); a built-in name = that tint
// everywhere; "custom" = the custom colour everywhere.
inline constexpr const char* kPages = "pages";

struct Settings {
    std::string tint = kPages;
    std::string custom = "#e84ca6";   // kept even while another choice is on
    int brightness = 0;               // -50 darker .. +50 lighter
    bool operator==(const Settings&) const = default;
};

// The window class for a page whose own tint is `page_tint`: "tint-sky",
// "tint-custom", ... An unknown name or a bad custom colour falls back to the
// page's own tint.
std::string css_class(const Settings& s, std::string_view page_tint);

// The tint with its background stops made lighter or darker (the glow stays).
Tint shaded(const Tint& t, int brightness);

// The generated stylesheet for a Settings: the custom tint's rules when
// custom is chosen, and the brightness rules (window.look.tint-X.shade) for
// every tint that can show. Empty when there is nothing to override.
std::string css(const Settings& s);

std::string encode(const Settings& s);
Settings decode(const std::string& text);   // anything unreadable: defaults
Settings load(const std::string& file);
bool save(const std::string& file, const Settings& s);

}  // namespace photos::model::colour
