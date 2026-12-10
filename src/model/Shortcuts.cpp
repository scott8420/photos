#include "model/Shortcuts.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace photos::model {

// ─────────────────────────────────────────────────────────────────────────────
// Accel formatting
// ─────────────────────────────────────────────────────────────────────────────
namespace {

std::string lower(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) o += char(std::tolower((unsigned char)c));
    return o;
}

// GTK key name -> display glyph. Single alpha keys uppercase; named keys map to a
// glyph where one reads better, otherwise the name is prettified.
std::string map_key(const std::string& key) {
    if (key.empty()) return "";
    static const std::map<std::string, std::string> named = {
        {"comma", ","},     {"period", "."},     {"question", "?"},
        {"slash", "/"},     {"minus", "\u2212"}, {"plus", "+"},
        {"equal", "="},     {"space", "Space"},
        {"Return", "Enter"},{"Escape", "Esc"},
        {"Left", "\u2190"}, {"Right", "\u2192"}, {"Up", "\u2191"}, {"Down", "\u2193"},
        {"Delete", "Del"},  {"BackSpace", "Backspace"},
        {"Page_Up", "Page Up"}, {"Page_Down", "Page Down"},
        {"KP_Add", "Keypad +"}, {"KP_Subtract", "Keypad \u2212"}, {"KP_0", "Keypad 0"},
    };
    auto it = named.find(key);
    if (it != named.end()) return it->second;
    if (key.size() == 1) {
        std::string s = key;
        s[0] = char(std::toupper((unsigned char)s[0]));
        return s;
    }
    std::string s = key;
    for (char& c : s)
        if (c == '_') c = ' ';
    return s;
}

// Split an accel into its modifier flags + bare key name. Shared by
// format_accel and any future consumer so they can't disagree.
struct Parsed { bool ctrl = false, alt = false, shift = false, super = false; std::string key; };

Parsed parse_accel(const std::string& accel) {
    Parsed p;
    std::size_t i = 0;
    while (i < accel.size()) {
        if (accel[i] == '<') {
            std::size_t j = accel.find('>', i);
            if (j == std::string::npos) break;
            const std::string ml = lower(accel.substr(i + 1, j - i - 1));
            if (ml == "ctrl" || ml == "control" || ml == "primary") p.ctrl = true;
            else if (ml == "alt" || ml == "mod1")                   p.alt = true;
            else if (ml == "shift")                                 p.shift = true;
            else if (ml == "super" || ml == "meta" || ml == "mod4") p.super = true;
            i = j + 1;
        } else {
            p.key = accel.substr(i);
            break;
        }
    }
    return p;
}

}  // namespace

std::string format_accel(const std::string& accel) {
    const Parsed p = parse_accel(accel);
    const std::string k = map_key(p.key);
    std::string out;
    auto add = [&](const std::string& s) {
        if (!out.empty()) out += "+";
        out += s;
    };
    if (p.ctrl)  add("Ctrl");
    if (p.alt)   add("Alt");
    if (p.shift) add("Shift");
    if (p.super) add("Super");
    if (!k.empty()) add(k);
    return out;
}

std::string ShortcutSpec::display_keys() const {
    if (!keys.empty()) return keys;
    std::string out;
    for (const auto& a : accels) {
        if (!out.empty()) out += "  /  ";
        out += format_accel(a);
    }
    return out;
}

// ─────────────────────────────────────────────────────────────────────────────
// The registry  (authored section [A-Z] -> row)
// ─────────────────────────────────────────────────────────────────────────────
const std::vector<ShortcutSpec>& shortcut_registry() {
    // Fields: {section, action, accels, keys, description}
    // action non-empty => wired via set_accels_for_action. keys empty => derived.
    // Deliberately small -- a seed proves the SHAPE, not a product's key set. It
    // carries one doc-only row so that half of the paradigm is exercised too.
    static const std::vector<ShortcutSpec> kReg = {
        // ── Compare (s017) ───────────────────────────────────────────────────
        {"Compare", "", {}, "1 \u2013 5  /  X", "Rate  /  reject the framed photo"},
        {"Compare", "", {}, "Tab  /  \u2192 \u2190", "Frame the next  /  previous photo"},
        {"Compare", "", {}, "K", "Keep the framed one, reject the others"},
        {"Compare", "", {}, "Scroll  /  drag  /  Z", "Zoom  /  pan  /  fit -- all of them together"},

        // ── Diagnostics ───────────────────────────────────────────────────────
        {"Diagnostics", "win.dump-registry", {"<Ctrl>d"}, "",
         "Dump the widget registry to the log"},

        // ── Edit (s046) ───────────────────────────────────────────────────────
        // Doc-only ON PURPOSE: an accelerator would take Ctrl+Z from every text
        // box. The window hears these instead (Shell_bindings.cpp).
        {"Edit", "", {}, "Ctrl+Z", "Undo -- anywhere but a text box (which keeps its own)"},
        {"Edit", "", {}, "Ctrl+Shift+Z  /  Ctrl+Y", "Redo"},

        // ── File ─────────────────────────────────────────────────────────────────
        {"File", "win.add-folder",    {"<Ctrl><Shift>o"}, "", "Add a folder to the library"},
        {"File", "win.rescan",        {"F5"},             "", "Look for new photos in the library folders"},
        {"File", "win.import",        {"<Ctrl><Shift>m"}, "", "Import from a memory card, a phone or a folder (s020)"},
        {"File", "win.export",        {"<Ctrl><Shift>e"}, "", "Export copies of the selected photos (resized, converted)"},

        // ── General ───────────────────────────────────────────────────────────
        {"General", "win.shortcuts",     {"<Ctrl>question", "<Ctrl>slash"}, "",
         "Keyboard shortcuts (this window)"},
        {"General", "win.about",         {"F1"}, "", "About Photos"},
        {"General", "win.quit",          {"<Ctrl>q"}, "", "Quit"},

        // ── Mouse ─────────────────────────────────────────────────────────────
        // Doc-only: a gesture is not a GAction, but the reader still needs it.
        {"Mouse", "", {}, "Right-click a folder", "Open it, hide it, or remove it from the library"},
        {"Mouse", "", {}, "Right-click the Duplicates page", "Move all extras to Trash  /  Find again (s021)"},

        // ── Photos (s002) ─────────────────────────────────────────────────────
        {"Photos", "win.toggle-info", {"<Ctrl>i", "<Alt>Return"}, "",
         "Info drawer -- the selected photos' details, editable"},
        {"Photos", "", {}, "Ctrl+A", "Select every photo shown"},
        {"Photos", "", {}, "Ctrl+click  /  Shift+click", "Add a photo  /  a range to the selection"},
        {"Photos", "", {}, "Enter  /  leave the field", "Keep an edit in the info drawer"},
        {"Photos", "", {}, "Double-click  /  Enter on a photo", "View it full size (s006)"},
        {"Photos", "", {}, "1 \u2013 5  /  0", "Rate the selected photos  /  clear the rating (s009)"},
        {"Photos", "", {}, "X", "Reject the selected photos  /  take the reject back"},
        {"Photos", "", {}, "Delete", "Move the selected photos to the Trash (asks first; Ctrl+Z brings them back)"},
        {"Photos", "", {}, "Right-click a photo", "View, rate, reject, add to an album, show in Files, move to Trash"},
        {"Photos", "", {}, "Drag photos onto an album", "Add them to it (s012)"},
        {"Photos", "", {}, "F2", "Rename the selected photo  /  several by a pattern (s013)"},
        {"Photos", "win.find", {"<Ctrl>f"}, "", "Search the photos  (words, camera:, place:, tag:, year:, after: ... -- hover the box)"},
        {"Photos", "", {}, "E", "Edit the photo: crop, rotate, straighten, light, colour -- the file never changes (s016)"},
        {"Photos", "", {}, "R  /  Shift+R", "Rotate right  /  left"},
        {"Photos", "", {}, "C", "Compare the selected photos side by side (one selected: its burst) (s017)"},
        {"Photos", "", {}, "Right-click an album", "Rename it  /  delete it (the photos stay)"},

        // ── Viewer (s006) ─────────────────────────────────────────────────────
        // Doc-only: the viewer hears these itself while it is open (it has the
        // focus), so they never shadow the grid's keys or a text box's.
        {"Viewer", "", {}, "\u2192  /  \u2190", "Next  /  previous photo"},
        {"Viewer", "", {}, "Home  /  End", "First  /  last photo"},
        {"Viewer", "", {}, "Space", "Slideshow -- play  /  pause"},
        {"Viewer", "", {}, "[  /  ]", "Slideshow -- slower  /  faster"},
        {"Viewer", "", {}, "+  /  \u2212  /  scroll", "Zoom in  /  out"},
        {"Viewer", "", {}, "Z  /  double-click", "Fit  \u2194  actual size"},
        {"Viewer", "", {}, "Ctrl+0  /  Ctrl+1", "Fit  /  actual size"},
        {"Viewer", "", {}, "1 \u2013 5  /  0  /  X", "Rate  /  clear  /  reject the photo shown"},
        {"Viewer", "", {}, "Drag", "Move a zoomed photo"},
        {"Viewer", "", {}, "F11  /  F", "Full screen"},
        {"Viewer", "", {}, "Delete", "Move the photo shown to the Trash (asks first)"},
        {"Viewer", "", {}, "Esc", "Stop the slideshow, then back to the photos"},
        {"Viewer", "", {}, "A", "Cull: after each rating key, on to the next photo"},
        {"Viewer", "", {}, "E", "Edit  (Enter: done, Esc: cancel, R / Shift+R: rotate, drag: crop)"},

    };
    return kReg;
}

// ─────────────────────────────────────────────────────────────────────────────
// Collision detection
// ─────────────────────────────────────────────────────────────────────────────
std::vector<std::string> find_accel_collisions() {
    std::map<std::string, std::pair<int, bool>> seen;  // accel -> {count, any_action}
    for (const auto& s : shortcut_registry())
        for (const auto& a : s.accels) {
            auto& e = seen[a];
            e.first += 1;
            if (!s.action.empty()) e.second = true;
        }
    std::vector<std::string> out;
    for (const auto& [accel, e] : seen)
        if (e.first >= 2 && e.second) out.push_back(accel);  // std::map keeps it sorted+unique
    return out;
}

}  // namespace photos::model
