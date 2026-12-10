#pragma once
// model/About -- s021. What the About window's tabs say, as data: Credits
// (who made Photos), Inclusions (every library it is built on, with its
// licence -- the duty that comes with using them) and Acknowledgments (the
// work it learned from or leans on). GTK-free so the selftest can hold the
// lists honest: no blank licence, no blank line, no duplicate.

#include <string>
#include <vector>

namespace photos::model::about {

struct Credit {
    std::string role;    // "Design and direction"
    std::string who;
};

struct Inclusion {
    std::string name;      // "gtkmm"
    std::string key;       // the version lookup key the UI fills in ("gtkmm", "gtk", ...)
    std::string license;   // SPDX-ish: "LGPL-2.1-or-later"
    std::string what;      // one line: what Photos uses it for
    std::string url;
    bool optional = false; // libshumate: the map works without it
    bool bundled = false;  // vendored in third_party/ (shipped inside the source)
};

struct Thanks {
    std::string who;
    std::string why;
};

const std::vector<Credit>&    credits();
const std::vector<Inclusion>& inclusions();
const std::vector<Thanks>&    acknowledgments();

std::string app_license();     // Photos' own licence line
std::string json_version();   // the vendored json.hpp's
std::string copyright();       // "Copyright 2026 Scott"

}  // namespace photos::model::about
