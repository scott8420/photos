#include "model/Trash.hpp"

#include <sys/stat.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

// model/Trash.cpp -- the freedesktop.org Trash, read back. See the header.

namespace photos::model::trash {

namespace fs = std::filesystem;

std::string url_decode(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            const int a = hex(s[i + 1]), b = hex(s[i + 2]);
            if (a >= 0 && b >= 0) { out += char(a * 16 + b); i += 2; continue; }
        }
        out += s[i];
    }
    return out;
}

std::optional<Info> parse_info(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string line;
    bool section = false;
    Info info;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') { section = line == "[Trash Info]"; continue; }
        if (!section) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const auto key = line.substr(0, eq), val = line.substr(eq + 1);
        if (key == "Path") info.path = url_decode(val);
        else if (key == "DeletionDate") info.deleted = val;
    }
    if (info.path.empty()) return std::nullopt;
    return info;
}

std::optional<Trashed> find(const std::string& original, const std::vector<Dir>& dirs) {
    std::optional<Trashed> best;
    const fs::path want = fs::path(original).lexically_normal();
    for (const auto& d : dirs) {
        std::error_code ec;
        const fs::path infodir = fs::path(d.dir) / "info";
        if (!fs::is_directory(infodir, ec)) continue;
        for (const auto& e : fs::directory_iterator(infodir, ec)) {
            if (e.path().extension() != ".trashinfo") continue;
            std::ifstream f(e.path());
            std::stringstream ss;
            ss << f.rdbuf();
            const auto info = parse_info(ss.str());
            if (!info) continue;
            fs::path from = info->path;
            if (from.is_relative()) {
                if (d.topdir.empty()) continue;   // the home Trash keeps absolute paths
                from = fs::path(d.topdir) / from;
            }
            if (from.lexically_normal() != want) continue;
            const fs::path file = fs::path(d.dir) / "files" / e.path().stem();
            if (!fs::exists(fs::symlink_status(file, ec))) continue;
            if (!best || info->deleted > best->deleted)
                best = Trashed{original, file.string(), e.path().string(), info->deleted};
        }
    }
    return best;
}

std::vector<Dir> dirs_for(const std::string& path, const std::string& home_trash, unsigned uid) {
    std::vector<Dir> out;
    if (!home_trash.empty()) out.push_back({home_trash, ""});
    // The top of path's volume: climb while the device stays the same.
    struct stat st{};
    fs::path p = fs::path(path).parent_path();
    if (::stat(p.c_str(), &st) != 0) return out;
    const auto dev = st.st_dev;
    struct stat hs{};
    const bool home_same = !home_trash.empty() &&
        ::stat(fs::path(home_trash).parent_path().c_str(), &hs) == 0 && hs.st_dev == dev;
    if (home_same) return out;
    fs::path top = p;
    while (top.has_parent_path() && top != top.root_path()) {
        struct stat up{};
        if (::stat(top.parent_path().c_str(), &up) != 0 || up.st_dev != dev) break;
        top = top.parent_path();
    }
    const std::string u = std::to_string(uid);
    out.push_back({(top / (".Trash-" + u)).string(), top.string()});
    out.push_back({(top / ".Trash" / u).string(), top.string()});
    return out;
}

bool restore(const Trashed& t, std::string* why) {
    std::error_code ec;
    const fs::path to = t.original;
    if (fs::exists(fs::symlink_status(to, ec))) {
        if (why) *why = "something is already at " + t.original;
        return false;
    }
    if (!fs::is_directory(to.parent_path(), ec)) {
        if (why) *why = "its folder is gone: " + to.parent_path().string();
        return false;
    }
    fs::rename(t.file, to, ec);
    if (ec) {
        // Another volume: copy, then remove.
        std::error_code ec2;
        fs::copy(t.file, to, fs::copy_options::copy_symlinks, ec2);
        if (ec2) { if (why) *why = ec2.message(); return false; }
        fs::remove_all(t.file, ec2);
    }
    fs::remove(t.info, ec);
    return true;
}

}  // namespace photos::model::trash
