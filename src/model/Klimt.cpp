#include "model/Klimt.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

// model/Klimt.cpp -- see the header.

namespace photos::model::klimt {

namespace {

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { if (!cur.empty()) out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string desktop_name() { return std::string(kAppId) + ".desktop"; }

// The folders a desktop file can live in, user first.
std::vector<std::string> app_dirs(const Env& env) {
    std::vector<std::string> out;
    const std::string data_home = !env.data_home.empty() ? env.data_home
                                : !env.home.empty()      ? env.home + "/.local/share"
                                                         : std::string{};
    if (!data_home.empty()) {
        out.push_back(data_home + "/applications");
        out.push_back(data_home + "/flatpak/exports/share/applications");
    }
    out.push_back("/var/lib/flatpak/exports/share/applications");
    for (const auto& d : split(env.data_dirs.empty() ? "/usr/local/share:/usr/share" : env.data_dirs, ':'))
        out.push_back(d + "/applications");
    return out;
}

std::vector<std::string> fixed(const Env& env) {
    std::vector<std::string> out;
    if (!env.home.empty()) {
        out.push_back(env.home + "/.local/bin/klimt");
        out.push_back(env.home + "/bin/klimt");
    }
    out.push_back("/usr/local/bin/klimt");
    out.push_back("/usr/bin/klimt");
    return out;
}

}  // namespace

std::string exec_of(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    bool entry = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.front() == '[') { entry = line == "[Desktop Entry]"; continue; }
        if (!entry || line.rfind("Exec", 0) != 0) continue;
        auto eq = line.find('=');
        if (eq == std::string::npos || line.find_first_not_of(" \t", 4) != eq) continue;   // "Exec=" not "ExecFoo="
        std::string v = line.substr(eq + 1);
        const auto b = v.find_first_not_of(" \t");
        if (b == std::string::npos) return {};
        v = v.substr(b);
        if (v.front() == '"') {
            const auto e = v.find('"', 1);
            return e == std::string::npos ? v.substr(1) : v.substr(1, e - 1);
        }
        return v.substr(0, v.find_first_of(" \t"));
    }
    return {};
}

std::vector<std::string> candidates(const Env& env) {
    std::vector<std::string> out;
    if (!env.saved.empty()) out.push_back(env.saved);
    if (!env.override_path.empty()) out.push_back(env.override_path);
    for (const auto& d : split(env.path, ':')) out.push_back(d + "/klimt");
    for (const auto& f : fixed(env)) out.push_back(f);
    for (const auto& d : app_dirs(env)) out.push_back(d + "/" + desktop_name());
    return out;
}

std::string find(const Env& env, const Runnable& runnable, const ReadFile& read) {
    if (!env.saved.empty() && runnable(env.saved)) return env.saved;
    if (!env.override_path.empty() && runnable(env.override_path)) return env.override_path;
    for (const auto& d : split(env.path, ':'))
        if (runnable(d + "/klimt")) return d + "/klimt";
    for (const auto& f : fixed(env))
        if (runnable(f)) return f;
    for (const auto& d : app_dirs(env)) {
        const auto text = read(d + "/" + desktop_name());
        if (text.empty()) continue;
        auto prog = exec_of(text);
        if (prog.empty()) continue;
        if (prog.front() == '/') { if (runnable(prog)) return prog; continue; }
        // A bare name: try it on PATH and in the usual places.
        for (const auto& p : split(env.path, ':'))
            if (runnable(p + "/" + prog)) return p + "/" + prog;
        if (!env.home.empty() && runnable(env.home + "/.local/bin/" + prog)) return env.home + "/.local/bin/" + prog;
        for (const char* p : {"/usr/local/bin/", "/usr/bin/"})
            if (runnable(p + prog)) return p + prog;
    }
    return {};
}

namespace {
Env process_env() {
    auto get = [](const char* k) { const char* v = std::getenv(k); return v ? std::string(v) : std::string{}; };
    return {load_saved(saved_file()), get("PHOTOS_KLIMT"), get("PATH"), get("HOME"), get("XDG_DATA_HOME"),
            get("XDG_DATA_DIRS")};
}
}  // namespace

std::string find() {
    return find(
        process_env(),
        [](const std::string& p) {
            std::error_code ec;
            return std::filesystem::is_regular_file(p, ec) && ::access(p.c_str(), X_OK) == 0;
        },
        [](const std::string& p) {
            std::ifstream in(p);
            if (!in) return std::string{};
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        });
}

std::vector<std::string> places_looked() { return candidates(process_env()); }

std::string saved_file() {
    const char* x = std::getenv("XDG_CONFIG_HOME");
    const char* h = std::getenv("HOME");
    const std::string base = x && *x ? std::string(x) : std::string(h ? h : "") + "/.config";
    return base + "/photos/klimt-path";
}

std::string load_saved(const std::string& file) {
    std::ifstream in(file);
    std::string line;
    if (!in || !std::getline(in, line)) return {};
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line.empty() || line.front() != '/' ? std::string{} : line;
}

bool save(const std::string& file, const std::string& path) {
    std::error_code ec;
    if (path.empty()) { std::filesystem::remove(file, ec); return !ec; }
    std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    out << path << "\n";
    return bool(out);
}

std::string tail(const std::string& text, int lines) {
    std::size_t end = text.size();
    while (end > 0 && (text[end - 1] == '\n' || text[end - 1] == '\r')) --end;
    std::size_t at = end;
    for (int n = 0; at > 0; --at)
        if (text[at - 1] == '\n' && ++n == lines) break;
    return text.substr(at, end - at);
}

}  // namespace photos::model::klimt
