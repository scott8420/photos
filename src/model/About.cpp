#include "model/About.hpp"

#include "json.hpp"

// model/About.cpp -- the About window's lists. See the header.

namespace photos::model::about {

const std::vector<Credit>& credits() {
    static const std::vector<Credit> v = {
        {"Design, direction and testing", "Scott"},
        {"Code", "Scott, with Claude (Anthropic)"},
        {"Seed", "Cairn -- Scott's gtkmm-4 application seed"},
        {"Look", "Rouster -- Scott's colourful page style"},
        {"App icon", "The glassy round camera button (s004)"},
    };
    return v;
}

const std::vector<Inclusion>& inclusions() {
    static const std::vector<Inclusion> v = {
        {"GTK 4", "gtk", "LGPL-2.1-or-later", "The toolkit: windows, widgets, drawing, input",
         "https://www.gtk.org", false, false},
        {"gtkmm 4", "gtkmm", "LGPL-2.1-or-later", "The C++ binding of GTK the whole UI is written in",
         "https://www.gtkmm.org", false, false},
        {"GLib / GIO (glibmm, giomm)", "glib", "LGPL-2.1-or-later",
         "Files, the Trash, file monitors, mounts (cameras and phones), main loop",
         "https://gitlab.gnome.org/GNOME/glib", false, false},
        {"gdk-pixbuf", "", "LGPL-2.1-or-later", "Reading photos and writing JPEG / PNG copies",
         "https://gitlab.gnome.org/GNOME/gdk-pixbuf", false, false},
        {"cairo (cairomm)", "", "LGPL-2.1-only OR MPL-1.1", "Drawing the viewer, the editor and the map pins",
         "https://www.cairographics.org", false, false},
        {"Pango (pangomm)", "", "LGPL-2.1-or-later", "Text", "https://pango.gnome.org", false, false},
        {"libshumate", "shumate", "LGPL-2.1-or-later", "The map's tiles (the Map page works without it)",
         "https://gitlab.gnome.org/GNOME/libshumate", true, false},
        {"spdlog", "spdlog", "MIT", "The log", "https://github.com/gabime/spdlog", false, false},
        {"{fmt}", "", "MIT", "Formatting the log lines (through spdlog)", "https://fmt.dev", false, false},
        {"JSON for Modern C++ (nlohmann/json)", "json", "MIT",
         "The edits, albums and settings files; vendored in third_party/json.hpp",
         "https://github.com/nlohmann/json", false, true},
    };
    return v;
}

const std::vector<Thanks>& acknowledgments() {
    static const std::vector<Thanks> v = {
        {"The GNOME and GTK developers", "for GTK 4, GLib, gdk-pixbuf, libshumate and the Adwaita icons"},
        {"The gtkmm developers", "for keeping C++ a first-class way to write GTK apps"},
        {"OpenStreetMap contributors", "for the map data behind the Map page's tiles (ODbL)"},
        {"Adobe's XMP specification", "for the .xmp sidecar format Photos writes ratings, tags and edits into"},
        {"The EXIF / CIPA DC-008 standard", "for the camera, date and GPS fields the Info drawer reads"},
        {"Neal Krawetz", "for the difference-hash (dHash) idea the Duplicates page uses for look-alikes"},
        {"Glenn Fowler, Landon Curt Noll and Kiem-Phong Vo", "for the FNV hash that spots identical files"},
        {"Klimt", "Scott's image editor, which Photos hands photos to for real editing"},
    };
    return v;
}

std::string app_license() {
    return "No licence chosen yet: all rights reserved by the author until one is added.";
}

std::string json_version() {
    return std::to_string(NLOHMANN_JSON_VERSION_MAJOR) + "." + std::to_string(NLOHMANN_JSON_VERSION_MINOR) + "." +
           std::to_string(NLOHMANN_JSON_VERSION_PATCH);
}

std::string copyright() { return "Copyright 2026 Scott"; }

}  // namespace photos::model::about
