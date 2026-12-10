#pragma once
// DupesPage -- s019. Duplicates: find them, look, keep one, trash the rest.
//
// "Find duplicates" hashes every photo on a worker (model::dupes: the file's
// bytes, and a 9 x 8 picture hash for look-alikes), using the cache in
// ~/.cache/photos/hashes.tsv so a second run only reads new or changed
// files. Each group is a row: its photos side by side, the one to keep
// marked (click another photo to keep that one instead), Compare, and Move
// the extras to the Trash -- which goes through the Shell's question and is
// undoable like any delete.

#include "widgets/Widgets.hpp"
#include "model/Library.hpp"
#include "model/Dupes.hpp"

#include <gtkmm/dropdown.h>
#include <gtkmm/popovermenu.h>
#include <giomm/simpleaction.h>
#include <glibmm/dispatcher.h>

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace photos {

class DupesPage : public widgets::Box {
public:
    explicit DupesPage(std::string_view name);
    ~DupesPage() override;

    // The library changed (a rescan, a trash, an undo): drop photos that went.
    void refresh(const model::Library& lib);

    std::function<void(const std::vector<std::string>&)> on_trash;     // the extras: the Shell asks first
    std::function<void(const std::vector<std::string>&)> on_compare;   // up to 4
    std::function<void(const std::string&)> on_view;

    static std::string cache_path();

private:
    void start();
    void finish();
    void show_groups();
    int  max_distance() const;
    std::vector<std::string> all_extras() const;   // every group's photos but its keeper
    void trash_all();                              // s021: all extras at once (the Shell asks)
    std::string keep_of(std::size_t group) const;

    widgets::Box            m_header;
    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::Box            m_bar;
    widgets::Button         m_find;
    Gtk::DropDown           m_how;
    widgets::Button         m_trash_all;
    widgets::ScrolledWindow m_scroll;
    Gtk::PopoverMenu        m_menu;               // s021: right-click on the page
    Glib::RefPtr<Gio::SimpleAction> m_trash_all_action;
    Gtk::Box                m_list{Gtk::Orientation::VERTICAL, 12};

    const model::Library*   m_lib = nullptr;
    std::vector<model::dupes::Item> m_items;          // from the last run
    std::vector<model::dupes::Group> m_groups;
    std::map<std::size_t, std::string> m_keep;        // a keeper the user chose, by group
    bool m_ran = false;

    // The worker.
    std::jthread m_worker;
    std::mutex m_mu;
    std::vector<model::dupes::Item> m_result;
    model::dupes::Cache m_cache;
    std::atomic<int> m_done{0};
    int m_total = 0;
    bool m_busy = false;
    Glib::Dispatcher m_progress, m_finished;
};

}  // namespace photos
