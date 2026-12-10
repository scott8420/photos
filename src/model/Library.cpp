#include "model/Library.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <string_view>

// model/Library.cpp -- the fixtures, the folder derivation, the words. No GTK.

namespace photos::model {

namespace {

struct FixtureFolder {
    const char* name;
    const char* month;      // "2026-08"
    int         count;
    Rgb         a, b;       // the folder's palette; each photo varies it
    // s002 -- what the drawer has to show. The camera per folder; a place and
    // a tag the whole folder shares (so multi-select has common values).
    const char* camera;     // "" = a screenshot: no camera, no exposure
    const char* lens;
    const char* place;
    const char* tag;
};

// Five folders, 32 photos. Palettes chosen so each folder reads as a place.
constexpr std::array<FixtureFolder, 5> kFolders{{
    {"Iceland 2026", "2026-08", 9, {56, 189, 248},  {15, 23, 42},
     "Fujifilm X-T5", "XF 16-55mm F2.8", "Vik, Iceland", "travel"},
    {"Garden",       "2026-06", 6, {163, 230, 53},  {20, 83, 45},
     "Google Pixel 9 Pro", "Main camera", "Home", "garden"},
    {"Family",       "2026-11", 8, {251, 146, 60},  {136, 19, 55},
     "Apple iPhone 16 Pro", "Main camera 24mm", "Grandma's house", "family"},
    {"Street",       "2026-03", 5, {148, 163, 184}, {30, 27, 75},
     "Leica Q3", "Summilux 28mm f/1.7", "Lisbon, Portugal", "street"},
    {"Screenshots",  "2026-10", 4, {167, 139, 250}, {49, 46, 129},
     "", "", "", "screenshot"},
}};

constexpr std::array<double, 6>      kApertures{1.7, 2.8, 4.0, 5.6, 8.0, 2.0};
constexpr std::array<const char*, 6> kShutters{"1/60", "1/125", "1/250", "1/500", "1/1000", "1/30"};
constexpr std::array<int, 6>         kIsos{100, 200, 400, 125, 800, 64};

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
            // s002 -- metadata. Deterministic, varied, some fields left blank.
            p.place  = f.place;
            p.tags   = {f.tag};
            if (i % 3 == 0) p.tags.push_back("favourites");
            std::sort(p.tags.begin(), p.tags.end());
            p.rating = (n * 7) % 6;            // 0..5
            if (i == 0) p.title = std::string(f.name) + " -- the first one";
            p.exif.camera = f.camera;
            p.exif.lens   = f.lens;
            if (*f.camera) {
                p.author        = "Scott";
                p.exif.aperture = kApertures[n % 6];
                p.exif.shutter  = kShutters[(n * 5) % 6];
                p.exif.iso      = kIsos[(n * 3) % 6];
                p.exif.focal_mm = 16 + (n * 11) % 40;
            } else {
                p.width = 2560; p.height = 1440;
            }
            p.exif.bytes = 1'200'000LL + (n * 337'211LL) % 4'800'000LL;
            // s005 -- the pixels: JPEG 8-bit RGB from cameras, PNG RGBA screenshots.
            p.exif.format   = *f.camera ? "JPEG" : "PNG";
            p.exif.bits     = 8;
            p.exif.channels = *f.camera ? 3 : 4;
            p.exif.colour   = *f.camera ? "RGB" : "RGBA";
            p.exif.modified = p.taken;
            if (*f.camera) {
                p.exif.colour_space  = "sRGB";
                p.exif.dpi           = 72;
                p.exif.flash         = (n % 5 == 0) ? "Fired" : "Did not fire";
                p.exif.white_balance = (n % 4 == 0) ? "Manual" : "Auto";
                p.exif.program       = (n % 3 == 0) ? "Aperture priority" : "Program";
                p.exif.metering      = "Matrix";
                p.exif.focal_35      = p.exif.focal_mm * 3 / 2;
                p.copyright          = "(c) 2026 Scott";
            }
            if (std::string_view(f.name) == "Iceland 2026") {
                p.exif.has_gps = true;
                p.exif.lat = 63.4186 + i * 0.01;
                p.exif.lon = -19.0060 - i * 0.02;
                p.exif.alt = 12 + i * 3;
            }
            if (std::string_view(f.name) == "Street") {   // s015: a second place on the map
                p.exif.has_gps = true;
                p.exif.lat = 38.7110 + i * 0.002;
                p.exif.lon = -9.1400 + i * 0.003;
            }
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
    m_original.clear();
    for (const auto& p : m_photos) m_original.emplace_back(p.id, meta_of(p));
    std::sort(m_original.begin(), m_original.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    m_reordered = false;
    resort();
}

void Library::resort() {
    // Newest first; ties keep a stable order by id, so an edit that sets a
    // date and an undo that puts it back land the photo in the same place.
    std::stable_sort(m_photos.begin(), m_photos.end(), [](const Photo& a, const Photo& b) {
        if (a.taken != b.taken) return a.taken > b.taken;
        return a.id < b.id;
    });
    m_folders = folders_of(m_photos);
}

std::optional<PhotoMeta> Library::get(const Id& id) const {
    const Photo* p = find(id);
    if (!p) return std::nullopt;
    return meta_of(*p);
}

void Library::put(const Id& id, const std::optional<PhotoMeta>& v) {
    if (!v) return;   // metadata never removes a photo
    if (m_loading == 0 && !(m_door && m_door())) ++m_strays;
    Photo* p = nullptr;
    for (auto& q : m_photos) if (q.id == id) { p = &q; break; }
    if (!p) return;
    const bool moved = p->taken != v->taken;
    set_meta(*p, *v);
    if (moved) { resort(); m_reordered = true; }
    if (m_changed) m_changed();
}

std::vector<Photo> Library::remove(const std::vector<Id>& ids) {
    std::vector<Photo> gone, kept;
    for (auto& p : m_photos) {
        if (std::find(ids.begin(), ids.end(), p.id) != ids.end()) gone.push_back(std::move(p));
        else kept.push_back(std::move(p));
    }
    m_photos = std::move(kept);
    if (!gone.empty()) { resort(); m_reordered = true; }
    return gone;
}

void Library::restore(std::vector<Photo> photos) {
    bool any = false;
    for (auto& p : photos) {
        if (find(p.id)) continue;   // already here (a rescan found it)
        m_photos.push_back(std::move(p));
        any = true;
    }
    if (any) { resort(); m_reordered = true; }
}

bool Library::relocate(const Id& id, const std::string& new_path) {
    for (auto& p : m_photos) {
        if (p.id != id) continue;
        p.path = new_path;
        const auto slash = new_path.rfind('/');
        p.folder = slash == std::string::npos ? std::string{} : new_path.substr(0, slash);
        p.name = slash == std::string::npos ? new_path : new_path.substr(slash + 1);
        resort();
        m_reordered = true;
        return true;
    }
    return false;
}

const Photo* Library::find_path(std::string_view path) const {
    for (const auto& p : m_photos) if (p.path == path) return &p;
    return nullptr;
}

std::optional<PhotoMeta> Library::original(const Id& id) const {
    auto it = std::lower_bound(m_original.begin(), m_original.end(), id,
                               [](const auto& e, const Id& k) { return e.first < k; });
    if (it == m_original.end() || it->first != id) return std::nullopt;
    return it->second;
}

PhotoMeta meta_of(const Photo& p) {
    PhotoMeta m;
    m.title = p.title;
    m.description = p.description;
    m.taken = p.taken;
    m.place = p.place;
    m.author = p.author;
    m.copyright = p.copyright;
    m.tags = p.tags;
    m.rating = p.rating;
    m.develop = p.develop;   // s016
    return m;
}

void set_meta(Photo& p, const PhotoMeta& m) {
    p.title = m.title;
    p.description = m.description;
    p.taken = m.taken;
    p.place = m.place;
    p.author = m.author;
    p.copyright = m.copyright;
    p.tags = m.tags;
    p.rating = m.rating;
    p.develop = m.develop;   // s016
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
