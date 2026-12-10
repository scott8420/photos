#include "model/Dupes.hpp"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <sstream>

// model/Dupes.cpp -- identical and look-alike photos. See the header.

namespace photos::model::dupes {

std::optional<std::uint64_t> file_hash(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::uint64_t h = 1469598103934665603ULL;
    char buf[1 << 16];
    while (in) {
        in.read(buf, sizeof buf);
        const auto n = in.gcount();
        for (std::streamsize i = 0; i < n; ++i) {
            h ^= static_cast<unsigned char>(buf[i]);
            h *= 1099511628211ULL;
        }
    }
    if (in.bad()) return std::nullopt;
    return h;
}

std::uint64_t dhash(const std::uint8_t* g) {
    std::uint64_t h = 0;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
            h = (h << 1) | (g[y * 9 + x] > g[y * 9 + x + 1] ? 1u : 0u);
    return h;
}

int distance(std::uint64_t a, std::uint64_t b) { return std::popcount(a ^ b); }

std::string keep_of(const std::vector<const Item*>& items) {
    if (items.empty()) return {};
    auto plain = [](const std::string& name) {
        // "IMG (2).jpg", "IMG copy.jpg", "IMG-1.jpg" read as copies.
        int score = 0;
        if (name.find(" (") != std::string::npos) ++score;
        if (name.find("copy") != std::string::npos || name.find("Copy") != std::string::npos) ++score;
        return score;
    };
    const auto* best = *std::min_element(items.begin(), items.end(), [&](const Item* a, const Item* b) {
        if (a->pixels != b->pixels) return a->pixels > b->pixels;
        if (a->bytes != b->bytes) return a->bytes > b->bytes;
        const int ar = std::max(a->rating, 0) + (a->edited ? 1 : 0), br = std::max(b->rating, 0) + (b->edited ? 1 : 0);
        if (ar != br) return ar > br;
        if (plain(a->name) != plain(b->name)) return plain(a->name) < plain(b->name);
        if (a->name.size() != b->name.size()) return a->name.size() < b->name.size();
        return a->name < b->name;
    });
    return best->id;
}

std::vector<Group> find(const std::vector<Item>& items, int max_distance) {
    const std::size_t n = items.size();
    std::vector<std::size_t> parent(n);
    std::iota(parent.begin(), parent.end(), 0);
    auto root = [&](std::size_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    auto join = [&](std::size_t a, std::size_t b) { parent[root(a)] = root(b); };
    // Identical: same size + same hash.
    std::map<std::pair<long long, std::uint64_t>, std::size_t> seen;
    for (std::size_t i = 0; i < n; ++i) {
        if (!items[i].exact) continue;
        auto [it, fresh] = seen.emplace(std::pair{items[i].bytes, items[i].exact}, i);
        if (!fresh) join(i, it->second);
    }
    // Look alike: dHash within max_distance.
    if (max_distance > 0)
        for (std::size_t i = 0; i < n; ++i) {
            if (!items[i].look) continue;
            for (std::size_t j = i + 1; j < n; ++j)
                if (items[j].look && distance(*items[i].look, *items[j].look) <= max_distance) join(i, j);
        }
    std::map<std::size_t, std::vector<std::size_t>> by_root;
    for (std::size_t i = 0; i < n; ++i) by_root[root(i)].push_back(i);
    std::vector<Group> out;
    for (auto& [r, members] : by_root) {
        if (members.size() < 2) continue;
        Group g;
        std::vector<const Item*> its;
        for (auto i : members) its.push_back(&items[i]);
        g.keep = keep_of(its);
        g.identical = std::all_of(its.begin(), its.end(), [&](const Item* x) {
            return x->exact && x->exact == its.front()->exact && x->bytes == its.front()->bytes;
        });
        g.ids.push_back(g.keep);
        for (const auto* x : its) if (x->id != g.keep) g.ids.push_back(x->id);
        out.push_back(std::move(g));
    }
    std::stable_sort(out.begin(), out.end(), [](const Group& a, const Group& b) {
        if (a.identical != b.identical) return a.identical;   // the sure ones first
        return a.ids.size() > b.ids.size();
    });
    return out;
}

std::vector<std::string> extras(const std::vector<Group>& groups) {
    std::vector<std::string> out;
    for (const auto& g : groups)
        for (const auto& id : g.ids) if (id != g.keep) out.push_back(id);
    return out;
}

std::string human_bytes(long long n) {
    char buf[32];
    if (n < 1024) std::snprintf(buf, sizeof buf, "%lld B", n);
    else if (n < 1024 * 1024) std::snprintf(buf, sizeof buf, "%.0f KB", n / 1024.0);
    else if (n < 1024LL * 1024 * 1024) std::snprintf(buf, sizeof buf, "%.1f MB", n / (1024.0 * 1024));
    else std::snprintf(buf, sizeof buf, "%.2f GB", n / (1024.0 * 1024 * 1024));
    return buf;
}

std::string summary(const std::vector<Group>& groups, const std::map<std::string, long long>& bytes_by_id) {
    if (groups.empty()) return "No duplicates";
    const auto ex = extras(groups);
    long long b = 0;
    for (const auto& id : ex) if (auto it = bytes_by_id.find(id); it != bytes_by_id.end()) b += it->second;
    return std::to_string(groups.size()) + (groups.size() == 1 ? " group" : " groups") + "  ·  " +
           std::to_string(ex.size()) + (ex.size() == 1 ? " extra photo" : " extra photos") + " (" + human_bytes(b) + ")";
}

Cache parse_cache(std::string_view text) {
    Cache c;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        // path \t size \t mtime \t exact(hex) \t look(hex or -)
        std::vector<std::string> f;
        std::size_t a = 0;
        for (;;) {
            const auto t = line.find('\t', a);
            f.push_back(line.substr(a, t == std::string::npos ? std::string::npos : t - a));
            if (t == std::string::npos) break;
            a = t + 1;
        }
        if (f.size() != 5 || f[0].empty()) continue;
        try {
            Cached e;
            e.size = std::stoll(f[1]);
            e.mtime = std::stoll(f[2]);
            e.exact = std::stoull(f[3], nullptr, 16);
            if (f[4] != "-") e.look = std::stoull(f[4], nullptr, 16);
            c[f[0]] = e;
        } catch (...) {}
    }
    return c;
}

std::string cache_text(const Cache& c) {
    std::string o;
    char buf[64];
    for (const auto& [path, e] : c) {
        if (path.find('\t') != std::string::npos || path.find('\n') != std::string::npos) continue;
        o += path;
        o += '\t' + std::to_string(e.size) + '\t' + std::to_string(e.mtime) + '\t';
        std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(e.exact));
        o += buf;
        o += '\t';
        if (e.look) { std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(*e.look)); o += buf; }
        else o += '-';
        o += '\n';
    }
    return o;
}

}  // namespace photos::model::dupes
