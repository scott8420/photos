#include "model/Albums.hpp"

#include "json.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

// model/Albums.cpp -- albums and their verbs. See the header.

namespace photos::model {

namespace {

std::string trim(std::string_view s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string_view::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    return std::string(s.substr(b, e - b + 1));
}

void tidy(std::vector<std::string>& v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    v.erase(std::remove(v.begin(), v.end(), std::string{}), v.end());
}

std::string count_label(std::size_t n) {
    return std::to_string(n) + (n == 1 ? " photo" : " photos");
}

std::string in_quotes(const std::string& s) { return "“" + s + "”"; }

}  // namespace

std::optional<Album> Albums::get(const Id& id) const {
    if (const auto* a = find(id)) return *a;
    return std::nullopt;
}

void Albums::put(const Id& id, const std::optional<Album>& v) {
    if (!(m_door && m_door())) ++m_strays;
    auto it = std::find_if(m_albums.begin(), m_albums.end(), [&](const auto& e) { return e.first == id; });
    if (!v) {
        if (it != m_albums.end()) m_albums.erase(it);
    } else if (it != m_albums.end()) {
        it->second = *v;
    } else {
        m_albums.emplace_back(id, *v);
        std::sort(m_albums.begin(), m_albums.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    }
    if (m_changed) m_changed();
}

int Albums::rewrite_paths(const std::vector<std::pair<std::string, std::string>>& from_to) {
    int n = 0;
    for (auto& [id, a] : m_albums) {
        bool any = false;
        for (auto& p : a.paths)
            for (const auto& [f, t] : from_to)
                if (p == f) { p = t; ++n; any = true; break; }
        if (any) tidy(a.paths);
    }
    if (n > 0 && m_changed) m_changed();
    return n;
}

std::vector<std::pair<Albums::Id, Album>> Albums::list() const {
    auto out = m_albums;
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        if (a.second.order != b.second.order) return a.second.order < b.second.order;
        return a.first < b.first;
    });
    return out;
}

const Album* Albums::find(const Id& id) const {
    for (const auto& [k, a] : m_albums) if (k == id) return &a;
    return nullptr;
}

Albums::Id Albums::new_id() {
    for (;;) {
        Id id = "album-" + std::to_string(m_next++);
        if (!find(id)) return id;
    }
}

int Albums::next_order() const {
    int n = 0;
    for (const auto& [k, a] : m_albums) n = std::max(n, a.order + 1);
    return n;
}

std::string Albums::to_json() const {
    nlohmann::json root = nlohmann::json::object();
    root["version"] = 1;
    root["next"] = m_next;
    nlohmann::json list = nlohmann::json::array();
    for (const auto& [id, a] : this->list())
        list.push_back({{"id", id}, {"name", a.name}, {"order", a.order}, {"paths", a.paths}});
    root["albums"] = list;
    return root.dump(2);
}

bool Albums::from_json(const std::string& text) {
    try {
        const auto root = nlohmann::json::parse(text);
        std::vector<std::pair<Id, Album>> got;
        for (const auto& e : root.at("albums")) {
            Album a;
            a.name = e.at("name").get<std::string>();
            a.order = e.value("order", 0);
            a.paths = e.value("paths", std::vector<std::string>{});
            tidy(a.paths);
            const Id id = e.at("id").get<std::string>();
            if (id.empty() || a.name.empty()) continue;
            got.emplace_back(id, std::move(a));
        }
        std::sort(got.begin(), got.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        m_albums = std::move(got);
        m_next = std::max(1, root.value("next", 1));
        if (m_changed) m_changed();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool Albums::save(const std::string& path) const {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << to_json() << '\n';
        if (!out.good()) return false;
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

bool Albums::load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    return from_json(ss.str());
}

namespace album {

std::string unique_name(const Albums& a, std::string_view wanted, const std::string& except_id) {
    std::string base = trim(wanted);
    if (base.empty()) base = "New album";
    auto taken = [&](const std::string& n) {
        for (const auto& [id, al] : a.list())
            if (id != except_id && al.name == n) return true;
        return false;
    };
    if (!taken(base)) return base;
    for (int i = 2;; ++i)
        if (const auto n = base + " " + std::to_string(i); !taken(n)) return n;
}

std::string create(AlbumJournal& j, Albums& a, std::string_view name, const Paths& paths) {
    Album al;
    al.name = unique_name(a, name);
    al.order = a.next_order();
    al.paths = paths;
    tidy(al.paths);
    const std::string id = a.new_id();
    j.run("New album " + in_quotes(al.name), {id}, [&] { a.put(id, al); });
    return a.find(id) ? id : std::string{};
}

bool rename(AlbumJournal& j, Albums& a, const std::string& id, std::string_view name) {
    const auto* cur = a.find(id);
    if (!cur) return false;
    const std::string n = trim(name);
    if (n.empty() || n == cur->name) return false;
    Album al = *cur;
    al.name = unique_name(a, n, id);
    return j.run("Rename album " + in_quotes(al.name), {id}, [&] { a.put(id, al); });
}

bool remove(AlbumJournal& j, Albums& a, const std::string& id) {
    const auto* cur = a.find(id);
    if (!cur) return false;
    const std::string label = "Delete album " + in_quotes(cur->name);
    return j.run(label, {id}, [&] { a.put(id, std::nullopt); });
}

bool add(AlbumJournal& j, Albums& a, const std::string& id, const Paths& paths) {
    const auto* cur = a.find(id);
    if (!cur) return false;
    Album al = *cur;
    std::size_t n = 0;
    for (const auto& p : paths)
        if (!p.empty() && std::find(al.paths.begin(), al.paths.end(), p) == al.paths.end()) { al.paths.push_back(p); ++n; }
    if (n == 0) return false;
    tidy(al.paths);
    return j.run("Add " + count_label(n) + " to " + in_quotes(al.name), {id}, [&] { a.put(id, al); });
}

bool take_out(AlbumJournal& j, Albums& a, const std::string& id, const Paths& paths) {
    const auto* cur = a.find(id);
    if (!cur) return false;
    Album al = *cur;
    const auto before = al.paths.size();
    al.paths.erase(std::remove_if(al.paths.begin(), al.paths.end(), [&](const std::string& p) {
        return std::find(paths.begin(), paths.end(), p) != paths.end(); }), al.paths.end());
    const auto n = before - al.paths.size();
    if (n == 0) return false;
    return j.run("Remove " + count_label(n) + " from " + in_quotes(al.name), {id}, [&] { a.put(id, al); });
}

const std::vector<Verb>& verbs() {
    static const std::vector<Verb> v = {
        {"rename",   [](AlbumJournal& j, Albums& a, const std::string& id) { return rename(j, a, id, "Renamed"); }},
        {"add",      [](AlbumJournal& j, Albums& a, const std::string& id) { return add(j, a, id, {"/x/new1.jpg", "/x/new2.jpg"}); }},
        {"take out", [](AlbumJournal& j, Albums& a, const std::string& id) {
             const auto* al = a.find(id);
             return al && !al->paths.empty() && take_out(j, a, id, {al->paths.front()}); }},
        {"delete",   [](AlbumJournal& j, Albums& a, const std::string& id) { return remove(j, a, id); }},
    };
    return v;
}

}  // namespace album
}  // namespace photos::model
