#include "model/Xmp.hpp"
#include "model/Metadata.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

// model/Xmp.cpp -- the sidecar's text both ways, and keeping it in step.
// A small, forgiving reader: it looks for the handful of properties Photos
// knows, in either form XMP allows (attribute or element), and ignores the
// rest. No GTK, no XML library.

namespace photos::model::xmp {

namespace fs = std::filesystem;

namespace {

std::string esc(std::string_view s) {
    std::string o;
    for (char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        case '\'': o += "&apos;"; break;
        default: o += c;
        }
    }
    return o;
}

void put_utf8(std::string& o, unsigned long cp) {
    if (cp < 0x80) o += char(cp);
    else if (cp < 0x800) { o += char(0xC0 | (cp >> 6)); o += char(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
        o += char(0xE0 | (cp >> 12)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F));
    } else {
        o += char(0xF0 | (cp >> 18)); o += char(0x80 | ((cp >> 12) & 0x3F));
        o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F));
    }
}

std::string unesc(std::string_view s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { o += s[i]; continue; }
        const auto semi = s.find(';', i);
        if (semi == std::string_view::npos || semi - i > 10) { o += '&'; continue; }
        const auto ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") o += '&';
        else if (ent == "lt") o += '<';
        else if (ent == "gt") o += '>';
        else if (ent == "quot") o += '"';
        else if (ent == "apos") o += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            unsigned long cp = 0;
            try {
                cp = (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X'))
                         ? std::stoul(std::string(ent.substr(2)), nullptr, 16)
                         : std::stoul(std::string(ent.substr(1)));
            } catch (...) { o += '&'; continue; }
            put_utf8(o, cp);
        } else { o += '&'; continue; }
        i = semi;
    }
    return o;
}

// The text between <name ...> and </name> (nullopt: no such element; "" for
// <name/>).
std::optional<std::string_view> element(std::string_view t, std::string_view name) {
    const std::string open = "<" + std::string(name);
    std::size_t at = 0;
    while ((at = t.find(open, at)) != std::string_view::npos) {
        const std::size_t after = at + open.size();
        if (after < t.size() && (t[after] == '>' || t[after] == ' ' || t[after] == '/' ||
                                 t[after] == '\n' || t[after] == '\t' || t[after] == '\r')) {
            const auto gt = t.find('>', after);
            if (gt == std::string_view::npos) return std::nullopt;
            if (t[gt - 1] == '/') return std::string_view{};
            const auto close = t.find("</" + std::string(name) + ">", gt);
            if (close == std::string_view::npos) return std::nullopt;
            return t.substr(gt + 1, close - gt - 1);
        }
        at = after;
    }
    return std::nullopt;
}

// name="value" anywhere (the attribute form of a simple property).
std::optional<std::string> attribute(std::string_view t, std::string_view name) {
    const std::string key = std::string(name) + "=";
    std::size_t at = 0;
    while ((at = t.find(key, at)) != std::string_view::npos) {
        // Not the tail of a longer name ("exif:DateTimeOriginal" vs "xx:Date...").
        if (at > 0 && t[at - 1] != ' ' && t[at - 1] != '\n' && t[at - 1] != '\t' && t[at - 1] != '\r') {
            at += key.size();
            continue;
        }
        const auto q = at + key.size();
        if (q >= t.size() || (t[q] != '"' && t[q] != '\'')) return std::nullopt;
        const auto end = t.find(t[q], q + 1);
        if (end == std::string_view::npos) return std::nullopt;
        return unesc(t.substr(q + 1, end - q - 1));
    }
    return std::nullopt;
}

// A simple property: attribute or element.
std::optional<std::string> simple(std::string_view t, std::string_view name) {
    if (auto a = attribute(t, name)) return a;
    if (auto e = element(t, name)) {
        std::string v = unesc(*e);
        if (v.find('<') != std::string::npos) return std::nullopt;   // not simple
        return v;
    }
    return std::nullopt;
}

// The rdf:li values of a Bag / Seq / Alt property (nullopt: not present).
std::optional<std::vector<std::string>> items(std::string_view t, std::string_view name) {
    auto e = element(t, name);
    if (!e) {
        if (auto a = attribute(t, name)) return std::vector<std::string>{*a};
        return std::nullopt;
    }
    std::vector<std::string> out;
    std::string_view body = *e;
    std::size_t at = 0;
    while ((at = body.find("<rdf:li", at)) != std::string_view::npos) {
        const auto gt = body.find('>', at);
        if (gt == std::string_view::npos) break;
        if (body[gt - 1] == '/') { at = gt; continue; }
        const auto close = body.find("</rdf:li>", gt);
        if (close == std::string_view::npos) break;
        out.push_back(unesc(body.substr(gt + 1, close - gt - 1)));
        at = close;
    }
    return out;
}

// "2026-08-14T10:22:00+02:00" / "2026:08:14 10:22:00" -> "2026-08-14 10:22".
std::optional<std::string> taken_of(std::string_view v) {
    if (v.size() < 16) return std::nullopt;
    std::string s(v.substr(0, 16));
    s[4] = '-';
    s[7] = '-';
    s[10] = ' ';
    if (!meta::valid_taken(s)) return std::nullopt;
    return s;
}

std::string alt(const char* name, const std::string& v) {
    return "   <" + std::string(name) + "><rdf:Alt><rdf:li xml:lang=\"x-default\">" + esc(v) +
           "</rdf:li></rdf:Alt></" + name + ">\n";
}

bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

}  // namespace

std::string sidecar_path(const std::string& photo_path) { return photo_path + ".xmp"; }

bool is_ours(std::string_view text) { return text.find(kCreator) != std::string_view::npos; }

std::string to_xmp(const PhotoMeta& m) {
    std::string o;
    o += "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n";
    o += "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n";
    o += " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n";
    o += "  <rdf:Description rdf:about=\"\"\n";
    o += "    xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"\n";
    o += "    xmlns:dc=\"http://purl.org/dc/elements/1.1/\"\n";
    o += "    xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\"\n";
    o += "    xmlns:exif=\"http://ns.adobe.com/exif/1.0/\"\n";
    o += "    xmlns:Iptc4xmpCore=\"http://iptc.org/std/Iptc4xmpCore/1.0/xmlns/\"\n";
    o += "    xmlns:photos=\"" + std::string(kNamespace) + "\"\n";   // s016
    o += "    xmp:CreatorTool=\"" + std::string(kCreator) + "\"\n";
    o += "    xmp:Rating=\"" + std::to_string(std::clamp(m.rating, -1, 5)) + "\"";
    if (meta::valid_taken(m.taken)) {
        std::string iso = m.taken;
        iso[10] = 'T';
        iso += ":00";
        o += "\n    photoshop:DateCreated=\"" + iso + "\"";
        o += "\n    exif:DateTimeOriginal=\"" + iso + "\"";
    }
    if (!m.develop.identity())   // s016: the edit, as text (model/Develop)
        o += "\n    photos:Develop=\"" + esc(develop::to_text(m.develop)) + "\"";
    o += ">\n";
    if (!m.title.empty())       o += alt("dc:title", m.title);
    if (!m.description.empty()) o += alt("dc:description", m.description);
    if (!m.copyright.empty())   o += alt("dc:rights", m.copyright);
    if (!m.author.empty())
        o += "   <dc:creator><rdf:Seq><rdf:li>" + esc(m.author) + "</rdf:li></rdf:Seq></dc:creator>\n";
    if (!m.place.empty())
        o += "   <Iptc4xmpCore:Location>" + esc(m.place) + "</Iptc4xmpCore:Location>\n";
    o += "   <dc:subject><rdf:Bag>";
    for (const auto& t : m.tags) o += "<rdf:li>" + esc(t) + "</rdf:li>";
    o += "</rdf:Bag></dc:subject>\n";
    o += "  </rdf:Description>\n </rdf:RDF>\n</x:xmpmeta>\n<?xpacket end=\"w\"?>\n";
    return o;
}

bool parse_into(std::string_view t, PhotoMeta& m) {
    if (t.find("rdf:RDF") == std::string_view::npos && t.find("x:xmpmeta") == std::string_view::npos)
        return false;
    if (auto v = items(t, "dc:title"); v && !v->empty())       m.title = v->front();
    if (auto v = items(t, "dc:description"); v && !v->empty()) m.description = v->front();
    if (auto v = items(t, "dc:rights"); v && !v->empty())      m.copyright = v->front();
    if (auto v = items(t, "dc:creator"); v && !v->empty()) {
        std::string a;
        for (const auto& x : *v) a += (a.empty() ? "" : ", ") + x;
        m.author = a;
    }
    if (auto v = simple(t, "Iptc4xmpCore:Location"); v && !v->empty()) m.place = *v;
    else if (auto c = simple(t, "photoshop:City"); c && !c->empty()) {
        m.place = *c;
        if (auto k = simple(t, "photoshop:Country"); k && !k->empty()) m.place += ", " + *k;
    }
    if (auto v = items(t, "dc:subject")) {
        std::vector<std::string> tags;
        for (const auto& x : *v) {
            const auto n = meta::normalize_tag(x);
            if (!n.empty() && std::find(tags.begin(), tags.end(), n) == tags.end()) tags.push_back(n);
        }
        std::sort(tags.begin(), tags.end());
        m.tags = std::move(tags);
    }
    if (auto v = simple(t, "xmp:Rating")) {
        try { m.rating = std::clamp(int(std::stod(*v)), -1, 5); } catch (...) {}
    }
    if (auto v = simple(t, "photos:Develop"))   // s016
        if (auto d = develop::from_text(*v)) m.develop = *d;
    for (const char* k : {"photoshop:DateCreated", "exif:DateTimeOriginal", "xmp:CreateDate"})
        if (auto v = simple(t, k))
            if (auto d = taken_of(*v)) { m.taken = *d; break; }
    return true;
}

void read_sidecar_into(Photo& p) {
    std::string text, path;
    const std::string a = sidecar_path(p.path);
    std::string b;
    if (const auto dot = p.path.rfind('.'); dot != std::string::npos && p.path.rfind('/') < dot)
        b = p.path.substr(0, dot) + ".xmp";
    if (read_file(a, text)) path = a;
    else if (!b.empty() && read_file(b, text)) path = b;
    else return;
    PhotoMeta m = meta_of(p);
    if (!parse_into(text, m)) return;
    p.exif.sidecar = path;
    p.exif.sidecar_ours = is_ours(text);
    set_meta(p, m);
}

void SidecarSync::reset(const Library& lib) {
    m_on_disk.clear();
    for (const auto& p : lib.photos()) m_on_disk[p.id] = meta_of(p);
}

std::vector<SidecarSync::Done> SidecarSync::sync(const Library& lib) {
    std::vector<Done> out;
    for (const auto& p : lib.photos()) {
        const auto now = meta_of(p);
        auto it = m_on_disk.find(p.id);
        if (it != m_on_disk.end() && it->second == now) continue;
        Result r = Result::Failed;
        std::error_code ec;
        const std::string path = sidecar_path(p.path);
        std::string old;
        if (!fs::is_regular_file(p.path, ec)) r = Result::NoPhotoFile;
        else if (read_file(path, old) && !is_ours(old)) r = Result::Foreign;
        else {
            const std::string text = to_xmp(now);
            if (text == old) r = Result::Unchanged;
            else {
                const std::string tmp = path + ".tmp";
                bool ok = false;
                {
                    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
                    ok = bool(f << text);
                }
                if (ok) fs::rename(tmp, path, ec);
                if (!ok || ec) { fs::remove(tmp, ec); r = Result::Failed; }
                else r = Result::Written;
            }
        }
        // Remember it either way: a foreign or failed one is not retried on
        // every step (it is in metadata.json; the next scan tries again).
        m_on_disk[p.id] = now;
        out.push_back({p.id, r});
    }
    return out;
}

const char* result_name(SidecarSync::Result r) {
    switch (r) {
    case SidecarSync::Result::Written:     return "written";
    case SidecarSync::Result::Unchanged:   return "unchanged";
    case SidecarSync::Result::Foreign:     return "another app's sidecar, left alone";
    case SidecarSync::Result::NoPhotoFile: return "no photo file";
    case SidecarSync::Result::Failed:      return "could not write";
    }
    return "";
}

}  // namespace photos::model::xmp
