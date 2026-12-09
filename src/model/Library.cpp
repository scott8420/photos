#include "model/Library.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>

// model/Library.cpp -- the fixtures, the folder derivation, the words. No GTK.

namespace photos::model {

namespace {

struct FixtureFolder {
    const char* name;
    const char* month;      // "2026-08"
    int         count;
    Rgb         a, b;       // the folder's palette; each photo varies it
};

// Five folders, 32 photos. Palettes chosen so each folder reads as a place.
constexpr std::array<FixtureFolder, 5> kFolders{{
    {"Iceland 2026", "2026-08", 9, {56, 189, 248},  {15, 23, 42}},
    {"Garden",       "2026-06", 6, {163, 230, 53},  {20, 83, 45}},
    {"Family",       "2026-11", 8, {251, 146, 60},  {136, 19, 55}},
    {"Street",       "2026-03", 5, {148, 163, 184}, {30, 27, 75}},
    {"Screenshots",  "2026-10", 4, {167, 139, 250}, {49, 46, 129}},
}};

std::uint8_t shift(std::uint8_t c, int by) {
    return static_cast<std::uint8_t>(std::clamp(int(c) + by, 0, 255));
}

}  // namespace

std::vector<Photo> FixtureSource::photos() const {
    std::vector<Photo> out;
    int n = 0;
    for (const auto& f : kFolders) {
        const std::string folder = std::string("/fixtures/Pictures/") + f.name;
        for (int i = 0; i < f.count; ++i, ++n) {
            Photo p;
            char buf[64];
            std::snprintf(buf, sizeof buf, "p%02d", n + 1);
            p.id = buf;
            std::snprintf(buf, sizeof buf, "IMG_%04d.jpg", 2040 + n * 7);
            p.name = buf;
            p.folder = folder;
            p.path = folder + "/" + p.name;
            std::snprintf(buf, sizeof buf, "%s-%02d %02d:%02d", f.month, 2 + i * 3, 8 + (i * 5) % 12,
                          (i * 17) % 60);
            p.taken = buf;
            const bool portrait = (n % 4) == 1;
            p.width  = portrait ? 3024 : 4032;
            p.height = portrait ? 4032 : 3024;
            const int v = (i * 23) % 60 - 30;
            p.top    = {shift(f.a.r, v), shift(f.a.g, -v / 2), shift(f.a.b, v / 3)};
            p.bottom = {shift(f.b.r, -v / 2), shift(f.b.g, v / 3), shift(f.b.b, v)};
            out.push_back(std::move(p));
        }
    }
    return out;
}

std::string folder_name(std::string_view path) {
    while (!path.empty() && path.back() == '/') path.remove_suffix(1);
    const auto at = path.rfind('/');
    return std::string(at == std::string_view::npos ? path : path.substr(at + 1));
}

std::vector<Folder> folders_of(const std::vector<Photo>& photos) {
    std::vector<Folder> out;
    std::map<std::string, std::size_t> at;
    for (const auto& p : photos) {
        auto it = at.find(p.folder);
        if (it == at.end()) {
            it = at.emplace(p.folder, out.size()).first;
            Folder f;
            f.path = p.folder;
            f.name = folder_name(p.folder);
            f.newest = p.taken;
            out.push_back(std::move(f));
        }
        auto& f = out[it->second];
        ++f.count;
        if (f.cover_ids.size() < 4) f.cover_ids.push_back(p.id);
    }
    return out;   // photos came newest first, so folders are in order of their newest photo
}

void Library::load(const PhotoSource& src) {
    m_source = src.describe();
    m_photos = src.photos();
    std::stable_sort(m_photos.begin(), m_photos.end(),
                     [](const Photo& a, const Photo& b) { return a.taken > b.taken; });
    m_folders = folders_of(m_photos);
}

std::vector<const Photo*> Library::in_folder(std::string_view folder) const {
    std::vector<const Photo*> out;
    for (const auto& p : m_photos)
        if (folder.empty() || p.folder == folder) out.push_back(&p);
    return out;
}

const Photo* Library::find(std::string_view id) const {
    for (const auto& p : m_photos) if (p.id == id) return &p;
    return nullptr;
}

const Folder* Library::folder(std::string_view path) const {
    for (const auto& f : m_folders) if (f.path == path) return &f;
    return nullptr;
}

std::string Library::summary() const {
    if (m_photos.empty()) return "No photos yet";
    const auto np = m_photos.size(), nf = m_folders.size();
    return std::to_string(np) + (np == 1 ? " photo in " : " photos in ") + std::to_string(nf) +
           (nf == 1 ? " folder" : " folders");
}

std::string pretty_date(std::string_view t) {
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (t.size() < 10) return std::string(t);
    const int m = (t[5] - '0') * 10 + (t[6] - '0');
    const int d = (t[8] - '0') * 10 + (t[9] - '0');
    if (m < 1 || m > 12 || d < 1 || d > 31) return std::string(t);
    return std::string(kMonths[m - 1]) + " " + std::to_string(d) + ", " + std::string(t.substr(0, 4));
}

const std::vector<int>& thumb_sizes() {
    static const std::vector<int> s = {96, 136, 184, 248};
    return s;
}

}  // namespace photos::model
