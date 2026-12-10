#include "model/FileOps.hpp"
#include "model/Xmp.hpp"

#include <algorithm>
#include <filesystem>
#include <set>

// model/FileOps.cpp -- moving and renaming photo files. See the header.

namespace photos::model::files {

namespace fs = std::filesystem;

std::string bad_name(std::string_view n) {
    if (n.empty()) return "A name can't be empty";
    if (n == "." || n == "..") return "That name is taken by the folder itself";
    if (n.find('/') != std::string_view::npos) return "A name can't contain /";
    if (n.find('\0') != std::string_view::npos) return "A name can't contain a null";
    if (n.size() > 255) return "That name is too long";
    return {};
}

std::pair<std::string, std::string> split_ext(std::string_view name) {
    const auto dot = name.rfind('.');
    if (dot == std::string_view::npos || dot == 0) return {std::string(name), ""};
    return {std::string(name.substr(0, dot)), std::string(name.substr(dot))};
}

std::string expand(std::string_view pattern, const Photo& p, int n) {
    const auto [stem, ext] = split_ext(p.name);
    if (pattern.empty()) return p.name;
    auto pad = [](int v, int w) {
        std::string s = std::to_string(v);
        while (int(s.size()) < w) s = "0" + s;
        return s;
    };
    std::string out;
    for (std::size_t i = 0; i < pattern.size();) {
        if (pattern[i] == '{') {
            const auto close = pattern.find('}', i);
            if (close != std::string_view::npos) {
                const auto tok = pattern.substr(i + 1, close - i - 1);
                std::string rep;
                bool known = true;
                if (tok == "name") rep = stem;
                else if (tok == "n") rep = std::to_string(n);
                else if (tok == "nn") rep = pad(n, 2);
                else if (tok == "nnn") rep = pad(n, 3);
                else if (tok == "nnnn") rep = pad(n, 4);
                else if (tok == "date") rep = p.taken.size() >= 10 ? p.taken.substr(0, 10) : "";
                else if (tok == "time") rep = p.taken.size() >= 16 ? p.taken.substr(11, 2) + "-" + p.taken.substr(14, 2) : "";
                else if (tok == "folder") rep = folder_name(p.folder);
                else known = false;
                if (known) { out += rep; i = close + 1; continue; }
            }
        }
        out += pattern[i++];
    }
    // No slashes from a folder name or a typo.
    std::replace(out.begin(), out.end(), '/', '-');
    return out + ext;
}

namespace {

// `want` (a full path) if free, else "stem (2).ext", "stem (3).ext"...
std::string free_path(const std::string& want, const std::set<std::string>& taken, const Exists& exists,
                      const std::string& self) {
    auto ok = [&](const std::string& p) { return p == self || (!taken.contains(p) && !exists(p)); };
    if (ok(want)) return want;
    const fs::path w(want);
    const auto [stem, ext] = split_ext(w.filename().string());
    for (int i = 2;; ++i) {
        const auto cand = (w.parent_path() / (stem + " (" + std::to_string(i) + ")" + ext)).string();
        if (ok(cand)) return cand;
    }
}

}  // namespace

std::vector<Move> plan_renames(const std::vector<const Photo*>& photos, const std::vector<std::string>& names,
                               const Exists& exists) {
    std::vector<Move> out;
    std::set<std::string> taken;
    // Files the batch moves away free their names -- unless another photo
    // in the batch keeps it; simplest safe rule: a batch never takes a name
    // that any photo in it has now, except a photo keeping its own.
    std::set<std::string> now;
    for (const auto* p : photos) now.insert(p->path);
    for (std::size_t i = 0; i < photos.size() && i < names.size(); ++i) {
        const auto* p = photos[i];
        if (!bad_name(names[i]).empty()) continue;
        const auto want = (fs::path(p->path).parent_path() / names[i]).string();
        auto blocked = taken;
        for (const auto& n : now) if (n != p->path) blocked.insert(n);
        const auto to = free_path(want, blocked, exists, p->path);
        taken.insert(to);
        if (to != p->path) out.push_back({p->path, to});
    }
    return out;
}

std::vector<Move> plan_move(const std::vector<const Photo*>& photos, const std::string& folder, const Exists& exists) {
    std::vector<Move> out;
    std::set<std::string> taken;
    for (const auto* p : photos) {
        if (fs::path(p->path).parent_path() == fs::path(folder)) continue;   // already there
        const auto to = free_path((fs::path(folder) / p->name).string(), taken, exists, "");
        taken.insert(to);
        out.push_back({p->path, to});
    }
    return out;
}

namespace {

bool move_one(const std::string& from, const std::string& to, std::string* why) {
    std::error_code ec;
    if (fs::exists(fs::symlink_status(to, ec))) {
        if (why) *why = "something is already at " + to;
        return false;
    }
    fs::rename(from, to, ec);
    if (!ec) return true;
    if (ec == std::errc::cross_device_link) {   // another disk: copy, then remove
        std::error_code e2;
        fs::copy_file(from, to, fs::copy_options::none, e2);
        if (!e2) { fs::remove(from, e2); return true; }
        fs::remove(to, ec);
        if (why) *why = e2.message();
        return false;
    }
    if (why) *why = from + ": " + ec.message();
    return false;
}

}  // namespace

bool apply(const std::vector<Move>& moves, std::string* why) {
    std::vector<Move> done;
    auto roll_back = [&] {
        for (auto it = done.rbegin(); it != done.rend(); ++it) move_one(it->to, it->from, nullptr);
    };
    for (const auto& m : moves) {
        if (!move_one(m.from, m.to, why)) { roll_back(); return false; }
        done.push_back(m);
        const auto sf = xmp::sidecar_path(m.from), st = xmp::sidecar_path(m.to);
        std::error_code ec;
        if (fs::exists(sf, ec)) {
            if (!move_one(sf, st, why)) { roll_back(); return false; }
            done.push_back({sf, st});
        }
    }
    return true;
}

std::vector<Move> reversed(const std::vector<Move>& moves) {
    std::vector<Move> out;
    for (auto it = moves.rbegin(); it != moves.rend(); ++it) out.push_back({it->to, it->from});
    return out;
}

bool on_disk(const std::string& path) {
    std::error_code ec;
    return fs::exists(fs::symlink_status(path, ec));
}

}  // namespace photos::model::files
