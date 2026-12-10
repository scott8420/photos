#pragma once
// ImportDialog / ExportDialog -- s020. The two windows for getting photos
// in and out (model::transfer has the rules). Each copies on a worker with
// a progress bar and can be stopped; neither touches the originals.

#include "model/Library.hpp"
#include "model/Transfer.hpp"

#include <gtkmm/window.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/progressbar.h>
#include <gtkmm/scale.h>
#include <glibmm/dispatcher.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace photos {

class ImportDialog : public Gtk::Window {
public:
    // `roots`: the library folders (where photos can go); `already`: the
    // import keys of the photos the library has.
    ImportDialog(Gtk::Window& parent, std::vector<std::string> roots, std::set<std::string> already, std::string home);
    ~ImportDialog() override;
    // Done: the folder the photos went to, how many.
    std::function<void(const std::string&, int)> on_done;

private:
    void scan(const std::string& source);
    void replan();
    void start();
    void finished();

    std::vector<std::string> m_roots;
    std::set<std::string> m_already;
    std::string m_home;
    std::vector<std::string> m_sources;   // the drop-down's paths
    std::string m_source;
    std::vector<model::transfer::Source> m_found;
    model::transfer::ImportPlan m_plan;

    Gtk::Box m_box{Gtk::Orientation::VERTICAL, 10};
    Gtk::DropDown m_from, m_to, m_layout;
    Gtk::Button m_choose{"Choose folder…"}, m_go{"Import"}, m_cancel{"Close"};
    Gtk::Label m_found_label, m_status;
    Gtk::ProgressBar m_bar;

    std::jthread m_worker;
    std::atomic<int> m_done{0};
    std::mutex m_mu;
    std::vector<model::transfer::Source> m_found_next;
    std::string m_errors;
    int m_copied = 0;
    bool m_busy = false;
    Glib::Dispatcher m_scanned, m_progress, m_copied_all;
};

class ExportDialog : public Gtk::Window {
public:
    ExportDialog(Gtk::Window& parent, std::vector<model::Photo> photos, std::string default_folder);
    ~ExportDialog() override;

private:
    void start();
    void finished();
    model::transfer::ExportOptions options() const;

    std::vector<model::Photo> m_photos;
    std::string m_folder;

    Gtk::Box m_box{Gtk::Orientation::VERTICAL, 10};
    Gtk::DropDown m_format, m_size;
    Gtk::Scale m_quality{Gtk::Orientation::HORIZONTAL};
    Gtk::CheckButton m_edits{"Apply the edits (crop, light, colour)"};
    Gtk::Entry m_pattern;
    Gtk::Button m_where, m_go{"Export"}, m_cancel{"Close"}, m_show{"Show in Files"};
    Gtk::Label m_status;
    Gtk::ProgressBar m_bar;

    std::jthread m_worker;
    std::atomic<int> m_done{0};
    std::mutex m_mu;
    std::string m_errors;
    int m_written = 0;
    bool m_busy = false;
    Glib::Dispatcher m_progress, m_all;
};

}  // namespace photos
