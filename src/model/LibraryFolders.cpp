#include "model/LibraryFolders.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unordered_set>

// model/LibraryFolders.cpp -- the list rules, the file, the combined scan. No GTK.

namespace photos::model {

namespace fs = std::filesystem;

std::string clean_folder(std::string_view path) {
    std::string s(path);
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    return s;
}

bool is_within(std::string_view path, std::string_view root) {
    if (root.size() > 1 && root.back() == '/') root.remove_suffix(1);
    if (path.size() > 1 && path.back() == '/') path.remove_suffix(1);
    if (path == root) return true;
    if (root == "/") return !path.empty() && path[0] == '/';
    return path.size() > root.size() && path.substr(0, root.size()) == root && path[root.size()] == '/';
}

AddRoot add_root(std::vector<std::string>& roots, std::string_view raw) {
    AddRoot r;
    const std::string path = clean_folder(raw);
    for (const auto& have : roots) {
        if (have == path) { r.result = AddRoot::Result::Already; return r; }
        if (is_within(path, have)) { r.result = AddRoot::Result::Covered; r.covered_by = have; return r; }
    }
    for (auto it = roots.begin(); it != roots.end();) {
        if (is_within(*it, path)) { r.absorbed.push_back(*it); it = roots.erase(it); }
        else ++it;
    }
    roots.push_back(path);
    r.result = r.absorbed.empty() ? AddRoot::Result::Added : AddRoot::Result::Absorbed;
    return r;
}

bool remove_root(std::vector<std::string>& roots, std::string_view raw) {
    const std::string path = clean_folder(raw);
    const auto it = std::find(roots.begin(), roots.end(), path);
    if (it == roots.end()) return false;
    roots.erase(it);
    return true;
}

std::optional<std::vector<std::string>> load_roots(const std::string& file) {
    std::ifstream in(file);
    if (!in) return std::nullopt;
    std::vector<std::string> roots;
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#' || line[0] == '-') continue;   // '-': a hidden folder
        add_root(roots, line);   // the list rules hold even for a hand-edited file
    }
    return roots;
}

bool save_roots(const std::string& file, const std::vector<std::string>& roots,
                const std::vector<std::string>& hidden) {
    std::error_code ec;
    fs::create_directories(fs::path(file).parent_path(), ec);
    const std::string tmp = file + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << "# Photos library folders, one per line\n";
        for (const auto& r : roots) out << r << '\n';
        for (const auto& h : hidden) out << '-' << h << '\n';
        if (!out) return false;
    }
    fs::rename(tmp, file, ec);
    return !ec;
}

std::vector<std::string> load_hidden(const std::string& file) {
    std::vector<std::string> out;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() > 1 && line[0] == '-') hide_folder(out, line.substr(1));
    }
    return out;
}

bool hide_folder(std::vector<std::string>& hidden, std::string_view raw) {
    const std::string path = clean_folder(raw);
    if (path.empty() || std::find(hidden.begin(), hidden.end(), path) != hidden.end()) return false;
    hidden.push_back(path);
    return true;
}

bool unhide_folder(std::vector<std::string>& hidden, std::string_view raw) {
    const std::string path = clean_folder(raw);
    const auto it = std::find(hidden.begin(), hidden.end(), path);
    if (it == hidden.end()) return false;
    hidden.erase(it);
    return true;
}

void drop_hidden(std::vector<Photo>& photos, const std::vector<std::string>& hidden) {
    if (hidden.empty()) return;
    std::unordered_set<std::string> h(hidden.begin(), hidden.end());
    std::erase_if(photos, [&](const Photo& p) { return h.contains(clean_folder(p.folder)); });
}

FoldersSource::FoldersSource(std::vector<std::string> roots, ScanOptions opt, std::string home)
    : m_roots(std::move(roots)), m_home(std::move(home)), m_opt(std::move(opt)) {}

std::string FoldersSource::describe() const {
    if (m_roots.empty()) return "No folders";
    std::string s = tilde(m_roots.front(), m_home);
    if (m_roots.size() > 1) s += " + " + std::to_string(m_roots.size() - 1) + " more";
    return s;
}

std::vector<Photo> FoldersSource::photos() const {
    std::vector<Photo> out;
    std::unordered_set<std::string> seen;
    for (const auto& root : m_roots) {
        if (m_opt.stop.stop_requested()) break;
        ScanOptions o = m_opt;
        o.limit = m_opt.limit > out.size() ? m_opt.limit - out.size() : 0;
        if (o.limit == 0) break;
        for (auto& p : FolderSource(root, o, m_home).photos())
            if (seen.insert(p.path).second) out.push_back(std::move(p));
    }
    return out;
}

int count_within(const std::vector<Photo>& photos, std::string_view root) {
    int n = 0;
    for (const auto& p : photos) if (is_within(p.folder, root)) ++n;
    return n;
}

}  // namespace photos::model
