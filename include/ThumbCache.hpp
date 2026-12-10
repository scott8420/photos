#pragma once
// ThumbCache -- s003. Real thumbnails, decoded off the UI thread.
//
// A tile asks from its draw (so only tiles on screen ask): ready() hands back a
// surface if one is in memory; otherwise request() queues the file and the tile
// keeps painting its placeholder. Two workers decode (newest request first, so
// what is on screen now beats what scrolled past), a Glib::Dispatcher brings
// each result back to the UI thread, and the asking tile redraws.
//
// Where pixels come from, cheapest first:
//   1. memory (an LRU of kKeep surfaces, ~400 KB each);
//   2. the shared freedesktop cache, ~/.cache/thumbnails/x-large (512 px),
//      when its Thumb::MTime matches the file -- what Files/Loupe made;
//   3. decoding the file at kShared px, EXIF orientation applied, then
//      written back to x-large so the next start (and Files) skip step 3.
//
// One instance, owned by the Shell; Thumbnail and FolderCover reach it with
// ThumbCache::get(). A failed file is remembered and keeps its placeholder.

#include <cairomm/surface.h>
#include <glibmm/dispatcher.h>
#include <sigc++/signal.h>

#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace photos {

class ThumbCache {
public:
    ThumbCache();
    ~ThumbCache();
    ThumbCache(const ThumbCache&) = delete;
    ThumbCache& operator=(const ThumbCache&) = delete;

    static ThumbCache* get();   // null before the Shell builds one

    // In memory now? (Marks it most-recently used.)
    Cairo::RefPtr<Cairo::ImageSurface> ready(const std::string& path);
    // Queue it; `done` runs once on the UI thread when it arrives (or fails).
    // Slots bound to a sigc::trackable (a widget) drop out when it dies.
    void request(const std::string& path, const sigc::slot<void()>& done);
    bool failed(const std::string& path) const { return m_failed.contains(path); }

    // s016: the file changed (Klimt saved it): drop what is kept for it.
    void forget(const std::string& path);
    // Forget queued work (a new folder replaced the library).
    void cancel_pending();

    static constexpr int kDecode = 384;   // in memory: the bounding box 248 px squares crop from
    static constexpr int kShared = 512;   // written to / read from ~/.cache/thumbnails/x-large
    static constexpr std::size_t kKeep = 600;

private:
    struct Result { std::string path; std::vector<unsigned char> argb; int w = 0, h = 0, stride = 0; };
    void work();
    void deliver();

    std::vector<std::jthread> m_workers;
    std::mutex m_mu;
    std::condition_variable m_cv;
    std::deque<std::string> m_queue;      // back = newest request
    std::deque<Result> m_done;
    bool m_stop = false;

    Glib::Dispatcher m_dispatch;

    // UI-thread only:
    std::unordered_map<std::string, sigc::signal<void()>> m_waiting;
    std::list<std::string> m_lru;         // front = most recent
    struct Entry { Cairo::RefPtr<Cairo::ImageSurface> s; std::list<std::string>::iterator at; };
    std::unordered_map<std::string, Entry> m_mem;
    std::unordered_set<std::string> m_failed;
};

}  // namespace photos
