#include "ThumbCache.hpp"
#include "Log.hpp"

#include <gdkmm/pixbuf.h>
#include <glibmm/checksum.h>
#include <glibmm/convert.h>
#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>
#include <gdkmm/general.h>
#include <cairomm/context.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>

// ThumbCache.cpp -- workers, the freedesktop cache, the hand-back.
//
// Thread rule: workers touch only gdk-pixbuf (safe off the main thread) and
// plain bytes. Cairo surfaces and sigc signals live on the UI thread.

namespace photos {

namespace {

ThumbCache* g_cache = nullptr;

std::string xlarge_dir() {
    return Glib::build_filename(Glib::get_user_cache_dir(), "thumbnails", "x-large");
}

// Decode one file -> premultiplied ARGB32 rows, ready for a Cairo surface.
bool load(const std::string& path, std::vector<unsigned char>& out, int& w, int& h, int& stride) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto mtime = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::clock_cast<std::chrono::system_clock>(fs::last_write_time(path, ec))
            .time_since_epoch()).count();
    if (ec) return false;

    Glib::RefPtr<Gdk::Pixbuf> pb;
    std::string uri, thumb;
    try {
        uri = Glib::filename_to_uri(path);
        thumb = Glib::build_filename(xlarge_dir(), Glib::Checksum::compute_checksum(
                                                       Glib::Checksum::Type::MD5, uri) + ".png");
    } catch (const Glib::Error&) {}

    // 2. the shared cache, if it is about this version of the file.
    if (!thumb.empty() && Glib::file_test(thumb, Glib::FileTest::EXISTS)) {
        try {
            auto c = Gdk::Pixbuf::create_from_file(thumb);
            if (c->get_option("tEXt::Thumb::MTime").raw() == std::to_string(mtime)) pb = c;
        } catch (const Glib::Error&) {}
    }
    // 3. decode the file itself.
    if (!pb) {
        try {
            pb = Gdk::Pixbuf::create_from_file(path, ThumbCache::kShared, ThumbCache::kShared, true);
            if (auto o = pb->apply_embedded_orientation()) pb = o;
        } catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Io)) lg->debug("thumb: {} -- {}", path, e.what());
            return false;
        }
        if (!thumb.empty()) {   // write it back: the next start, and Files, skip the decode
            try {
                g_mkdir_with_parents(xlarge_dir().c_str(), 0700);
                const std::string tmp = thumb + ".photos-tmp";
                pb->save(tmp, "png", {"tEXt::Thumb::URI", "tEXt::Thumb::MTime"},
                         {uri, std::to_string(mtime)});
                std::filesystem::rename(tmp, thumb, ec);
            } catch (const Glib::Error&) {}
        }
    }

    // Memory keeps kDecode px (the shared file is kShared, the spec's x-large).
    if (const int big = std::max(pb->get_width(), pb->get_height()); big > ThumbCache::kDecode) {
        const double k = double(ThumbCache::kDecode) / big;
        pb = pb->scale_simple(std::max(1, int(pb->get_width() * k + 0.5)),
                              std::max(1, int(pb->get_height() * k + 0.5)), Gdk::InterpType::BILINEAR);
    }
    w = pb->get_width();
    h = pb->get_height();
    stride = w * 4;
    out.assign(std::size_t(stride) * h, 0);
    const int n = pb->get_n_channels();
    const bool alpha = pb->get_has_alpha();
    const int rs = pb->get_rowstride();
    const guint8* src = pb->get_pixels();
    for (int y = 0; y < h; ++y) {
        const guint8* s = src + std::size_t(y) * rs;
        auto* d = reinterpret_cast<std::uint32_t*>(out.data() + std::size_t(y) * stride);
        for (int x = 0; x < w; ++x, s += n) {
            const std::uint32_t a = alpha ? s[3] : 255;
            const std::uint32_t r = s[0] * a / 255, g = s[1] * a / 255, b = s[2] * a / 255;
            d[x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    return true;
}

}  // namespace

ThumbCache::ThumbCache() {
    g_cache = this;
    m_dispatch.connect(sigc::mem_fun(*this, &ThumbCache::deliver));
    for (int i = 0; i < 2; ++i) m_workers.emplace_back([this] { work(); });
}

ThumbCache::~ThumbCache() {
    {
        std::lock_guard lk(m_mu);
        m_stop = true;
        m_queue.clear();
    }
    m_cv.notify_all();
    m_workers.clear();   // joins
    if (g_cache == this) g_cache = nullptr;
}

ThumbCache* ThumbCache::get() { return g_cache; }

Cairo::RefPtr<Cairo::ImageSurface> ThumbCache::ready(const std::string& path) {
    auto it = m_mem.find(path);
    if (it == m_mem.end()) return {};
    m_lru.splice(m_lru.begin(), m_lru, it->second.at);
    return it->second.s;
}

void ThumbCache::request(const std::string& path, const sigc::slot<void()>& done) {
    if (m_failed.contains(path)) return;
    auto [it, fresh] = m_waiting.try_emplace(path);
    it->second.connect(done);
    std::lock_guard lk(m_mu);
    if (!fresh) {   // already queued: move it to the front of the line
        auto q = std::find(m_queue.begin(), m_queue.end(), path);
        if (q != m_queue.end()) { m_queue.erase(q); m_queue.push_back(path); }
        return;
    }
    m_queue.push_back(path);
    m_cv.notify_one();
}

void ThumbCache::forget(const std::string& path) {
    if (auto it = m_mem.find(path); it != m_mem.end()) {
        m_lru.erase(it->second.at);
        m_mem.erase(it);
    }
    m_failed.erase(path);
}

void ThumbCache::cancel_pending() {
    std::lock_guard lk(m_mu);
    for (const auto& p : m_queue) m_waiting.erase(p);
    m_queue.clear();
}

void ThumbCache::work() {
    for (;;) {
        std::string path;
        {
            std::unique_lock lk(m_mu);
            m_cv.wait(lk, [this] { return m_stop || !m_queue.empty(); });
            if (m_stop) return;
            path = std::move(m_queue.back());
            m_queue.pop_back();
        }
        Result r{path};
        if (!load(path, r.argb, r.w, r.h, r.stride)) r.w = 0;
        {
            std::lock_guard lk(m_mu);
            if (m_stop) return;
            m_done.push_back(std::move(r));
        }
        m_dispatch.emit();
    }
}

void ThumbCache::deliver() {
    std::deque<Result> got;
    {
        std::lock_guard lk(m_mu);
        got.swap(m_done);
    }
    for (auto& r : got) {
        if (r.w == 0) {
            m_failed.insert(r.path);
        } else if (!m_mem.contains(r.path)) {
            auto s = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, r.w, r.h);
            s->flush();
            unsigned char* dst = s->get_data();
            const int ds = s->get_stride();
            for (int y = 0; y < r.h; ++y)
                std::memcpy(dst + std::size_t(y) * ds, r.argb.data() + std::size_t(y) * r.stride, r.stride);
            s->mark_dirty();
            m_lru.push_front(r.path);
            m_mem.emplace(r.path, Entry{s, m_lru.begin()});
            while (m_mem.size() > kKeep) {
                m_mem.erase(m_lru.back());
                m_lru.pop_back();
            }
        }
        auto w = m_waiting.extract(r.path);
        if (!w.empty()) w.mapped().emit();
    }
}

}  // namespace photos
