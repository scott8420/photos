#include "model/Transfer.hpp"
#include "model/FolderSource.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>

// model/Transfer.cpp -- import and export plans. See the header.

namespace photos::model::transfer {

namespace fs = std::filesystem;

const std::vector<LayoutChoice>& layouts() {
    static const std::vector<LayoutChoice> l = {
        {Layout::ByDay, "By day  (2026/2026-08-14)"},
        {Layout::ByMonth, "By month  (2026/08)"},
        {Layout::OneFolder, "One folder  (Import 2026-12-10)"},
        {Layout::Flat, "Straight into the folder"},
    };
    return l;
}

std::vector<Source> find_sources(const std::string& root, std::stop_token stop) {
    std::vector<Source> out;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        if (stop.stop_requested()) break;
        const auto name = it->path().filename().string();
        if (!name.empty() && name[0] == '.') {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || !is_photo_file(name)) continue;
        Source s;
        s.path = it->path().string();
        s.name = name;
        s.bytes = (long long)it->file_size(ec);
        // The date: the JPEG's EXIF (its first 256 KB is plenty), else the file's time.
        std::string head(256 * 1024, '\0');
        {
            std::ifstream in(s.path, std::ios::binary);
            in.read(head.data(), std::streamsize(head.size()));
            head.resize(std::size_t(in.gcount()));
        }
        if (auto t = jpeg_exif_taken(head)) s.taken = *t;
        else {
            const auto ft = fs::last_write_time(it->path(), ec);
            if (!ec) {
                const auto sys = std::chrono::time_point_cast<std::chrono::seconds>(
                    ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
                s.taken = taken_from_time(std::chrono::system_clock::to_time_t(sys));
            }
        }
        out.push_back(std::move(s));
    }
    std::stable_sort(out.begin(), out.end(), [](const Source& a, const Source& b) { return a.taken < b.taken; });
    return out;
}

std::string folder_for(const Source& s, Layout layout, std::string_view today) {
    const bool dated = s.taken.size() >= 10;
    switch (layout) {
    case Layout::ByDay:   return dated ? s.taken.substr(0, 4) + "/" + s.taken.substr(0, 10) : "Undated";
    case Layout::ByMonth: return dated ? s.taken.substr(0, 4) + "/" + s.taken.substr(5, 2) : "Undated";
    case Layout::OneFolder: return "Import " + std::string(today);
    case Layout::Flat: return "";
    }
    return "";
}

std::string import_key(std::string_view name, long long bytes) {
    return std::string(name) + "|" + std::to_string(bytes);
}

namespace {
// `dir/name`, or `dir/stem (2).ext` ... -- free on disk and in `taken`.
std::string free_path(const std::string& dir, const std::string& name, std::set<std::string>& taken,
                      const files::Exists& exists) {
    const auto [stem, ext] = files::split_ext(name);
    for (int n = 1;; ++n) {
        const std::string cand = (fs::path(dir) / (n == 1 ? name : stem + " (" + std::to_string(n) + ")" + ext)).string();
        if (!taken.contains(cand) && !exists(cand)) {
            taken.insert(cand);
            return cand;
        }
    }
}
}  // namespace

ImportPlan plan_import(const std::vector<Source>& sources, const std::string& dest_root, Layout layout,
                       std::string_view today, const std::set<std::string>& already, const files::Exists& exists) {
    ImportPlan plan;
    std::set<std::string> taken, seen;
    for (const auto& s : sources) {
        const auto key = import_key(s.name, s.bytes);
        if (already.contains(key) || seen.contains(key)) { plan.skipped.push_back(s.path); continue; }
        seen.insert(key);
        const auto sub = folder_for(s, layout, today);
        const auto dir = sub.empty() ? dest_root : (fs::path(dest_root) / sub).string();
        plan.copies.push_back({s.path, free_path(dir, s.name, taken, exists)});
        plan.bytes += s.bytes;
    }
    return plan;
}

bool copy_file(const std::string& from, const std::string& to, std::string* why) {
    std::error_code ec;
    fs::create_directories(fs::path(to).parent_path(), ec);
    if (ec) { if (why) *why = "Can't make " + fs::path(to).parent_path().string() + ": " + ec.message(); return false; }
    if (fs::exists(to, ec)) { if (why) *why = to + " is already there"; return false; }
    fs::copy_file(from, to, fs::copy_options::none, ec);
    if (ec) { if (why) *why = "Can't copy " + from + ": " + ec.message(); return false; }
    // Keep the file's time (a photo's mtime is often its only date).
    const auto t = fs::last_write_time(from, ec);
    if (!ec) fs::last_write_time(to, t, ec);
    return true;
}

const std::vector<int>& long_sides() {
    static const std::vector<int> s = {0, 3840, 2560, 2048, 1600, 1080};
    return s;
}

std::pair<int, int> export_size(int w, int h, int long_side) {
    if (w <= 0 || h <= 0) return {w, h};
    const int big = std::max(w, h);
    if (long_side <= 0 || big <= long_side) return {w, h};
    const double k = double(long_side) / big;
    return {std::max(1, int(w * k + 0.5)), std::max(1, int(h * k + 0.5))};
}

std::string export_ext(const Photo& p, const ExportOptions& o) {
    if (o.format == Format::Jpeg) return ".jpg";
    if (o.format == Format::Png) return ".png";
    auto ext = files::split_ext(p.name).second;
    for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".png" ? ".png" : ".jpg";   // what Photos can write
}

std::vector<files::Move> plan_export(const std::vector<const Photo*>& photos, const std::string& folder,
                                     const ExportOptions& o, const files::Exists& exists) {
    std::vector<files::Move> out;
    std::set<std::string> taken;
    int n = 0;
    for (const auto* p : photos) {
        ++n;
        auto stem = files::expand(o.pattern.empty() ? "{name}" : o.pattern, *p, n);
        stem = files::split_ext(stem).first;   // expand() keeps the photo's own extension
        if (stem.empty() || !files::bad_name(stem).empty()) stem = files::split_ext(p->name).first;
        out.push_back({p->path, free_path(folder, stem + export_ext(*p, o), taken, exists)});
    }
    return out;
}

}  // namespace photos::model::transfer
