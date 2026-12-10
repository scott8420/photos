#include "Shell.hpp"

#include <algorithm>

#include <memory>
#include <glibmm/main.h>
#include "AboutWindow.hpp"
#include "ColourWindow.hpp"
#include "model/Klimt.hpp"
#include <giomm/subprocess.h>
#include <giomm/subprocesslauncher.h>
#include <fstream>
#include <sstream>
#include <unistd.h>
#include <gtkmm/stylecontext.h>
#include "ShortcutsDialog.hpp"
#include "Log.hpp"
#include "Registry.hpp"

#include <gtkmm/filedialog.h>
#include <gtkmm/alertdialog.h>
#include <gtkmm/filelauncher.h>
#include "model/Trash.hpp"
#include "model/Xmp.hpp"
#include "model/FileOps.hpp"
#include "model/Compare.hpp"
#include "model/Transfer.hpp"
#include <set>
#include "Develop.hpp"
#include "ThumbCache.hpp"
#include <giomm/filemonitor.h>
#include <glibmm/spawn.h>
#include <unistd.h>
#include <giomm/asyncresult.h>
#include <giomm/file.h>

#include <filesystem>
#include <glibmm/miscutils.h>
#include <glibmm/fileutils.h>

// Shell_handlers.cpp -- HANDLERS. Slot bodies: what a user action actually does.
// Each is small and single-concern; orchestration it shares lives in helpers.

namespace photos {

// ── s001 -- the library ──────────────────────────────────────────────────────

void Shell::on_nav(const std::string& id) {  // handler: a sidebar row -> page + tint
    if (m_nav_rebuilding) return;
    // s012: the ALBUMS rows: "album:<id>" opens it, "album-new" asks a name.
    if (id == "album-new") { on_new_album({}); return; }
    if (id.rfind("album:", 0) == 0) { on_open_album(id.substr(6)); return; }
    if (id == "library" && !m_album.empty()) { m_album.clear(); show_album_scope(); }
    if (!m_stack.get_child_by_name(id)) return;
    m_stack.set_visible_child(id);
    std::string tint;
    for (const auto& e : m_nav_entries) if (!e.section && e.id == id) tint = e.tint;
    set_page_tint(tint);
    update_undo_ui();   // s002: which journal Ctrl+Z means depends on the page
    if (auto lg = log::get(log::Area::Shell)) lg->debug("nav -> {} ({})", id, tint);
}

void Shell::on_open_folder(const std::string& path) {  // handler: a folder card
    m_folder = path;
    m_album.clear();   // s012: a folder and an album don't stack
    show_album_scope();
    m_library_page.show(m_library, m_folder);
    show_page("library");
    if (auto lg = log::get(log::Area::Shell)) lg->info("folder: {}", path);
}

void Shell::on_clear_folder() {  // handler: the chip's x
    m_folder.clear();
    if (!m_album.empty()) {   // s012: the chip is the album's
        m_album.clear();
        show_album_scope();
        show_page("library");
        return;
    }
    m_library_page.show(m_library, m_folder);
}

// s014: a month (or a year) on the Timeline -> All photos, every folder,
// narrowed to it. The rest of the filter (search, rating, tag) stays.
void Shell::on_open_when(const std::string& key) {  // handler
    m_folder.clear();
    m_album.clear();
    show_album_scope();
    auto f = m_library_page.filter();
    f.when = key;
    m_library_page.show(m_library, m_folder);
    m_library_page.set_filter(f);
    show_page("library");
    if (auto lg = log::get(log::Area::Shell)) lg->info("timeline: {}", key);
}

// s015: a pin on the Map -> All photos, every folder, near it.
void Shell::on_open_area(const model::geo::Pin& pin) {  // handler
    m_folder.clear();
    m_album.clear();
    show_album_scope();
    auto f = m_library_page.filter();
    f.area = pin.area;
    f.area_label = model::geo::area_label(pin);
    m_library_page.show(m_library, m_folder);
    m_library_page.set_filter(f);
    show_page("library");
    if (auto lg = log::get(log::Area::Shell)) lg->info("map: {} ({} photos)", f.area_label, pin.ids.size());
}

// s015: right-click -> Show on map: the first selected photo with a location.
void Shell::on_show_on_map() {  // handler
    for (const auto& id : m_photo_sel) {
        const auto* p = m_library.find(id);
        if (!p || !model::geo::located(*p)) continue;
        if (m_window_stack.get_visible_child_name() == "viewer") on_close_viewer();
        show_page("map");
        m_map_page.center_on(p->exif.lat, p->exif.lon);
        return;
    }
    m_library_page.say(m_photo_sel.size() == 1 ? "This photo has no location"
                                               : "None of the selected photos has a location");
}

// ── s020: import + export ───────────────────────────────────────────────────
void Shell::on_import() {  // handler
    if (m_fixtures) { show_error("Fixtures have no folders", "Import copies into a library folder; start without PHOTOS_FIXTURES."); return; }
    if (m_roots.empty()) { show_error("No library folder yet", "Add a folder first (Ctrl+Shift+O) -- photos are imported into it."); return; }
    std::set<std::string> already;
    for (const auto& p : m_library.photos()) already.insert(model::transfer::import_key(p.name, p.exif.bytes));
    m_import = std::make_unique<ImportDialog>(*this, m_roots, std::move(already), Glib::get_home_dir());
    m_import->on_done = [this](const std::string& folder, int n) {
        if (n > 0) on_rescan();
        if (auto lg = log::get(log::Area::Io)) lg->info("import: {} into {}", n, folder);
    };
    m_import->signal_close_request().connect([this] {
        Glib::signal_idle().connect_once([this] { m_import.reset(); });
        return false;
    }, false);
    m_import->present();
}

void Shell::on_export() {  // handler
    std::vector<std::string> ids = m_photo_sel;
    if (m_viewer.is_open() && !m_viewer.current().empty()) ids = {m_viewer.current()};
    std::vector<model::Photo> photos;
    for (const auto& id : ids)
        if (const auto* p = m_library.find(id); p && model::files::on_disk(p->path)) photos.push_back(*p);
    if (photos.empty()) {
        m_library_page.say(m_fixtures ? std::string("Fixtures have no files to export")
                                      : std::string("Select the photos to export first"));
        return;
    }
    const auto folder = (std::filesystem::path(Glib::get_user_special_dir(Glib::UserDirectory::PICTURES).empty()
                                                   ? Glib::get_home_dir()
                                                   : Glib::get_user_special_dir(Glib::UserDirectory::PICTURES)) /
                         "Export").string();
    m_export = std::make_unique<ExportDialog>(*this, std::move(photos), folder);
    m_export->signal_close_request().connect([this] {
        Glib::signal_idle().connect_once([this] { m_export.reset(); });
        return false;
    }, false);
    m_export->present();
}

// ── s017: compare + cull ────────────────────────────────────────────────────
// Two to four selected photos side by side; ONE selected opens its burst
// (the shots around it, same camera, within a minute).
void Shell::on_compare() {  // handler
    std::vector<std::string> ids = m_photo_sel;
    if (ids.size() == 1) {
        std::vector<const model::Photo*> shown;
        for (const auto& id : m_library_page.shown())
            if (const auto* p = m_library.find(id)) shown.push_back(p);
        ids = model::cull::burst_of(shown, ids.front());
    }
    if (ids.size() < 2) {
        m_library_page.say(m_photo_sel.empty() ? "Select 2 to 4 photos to compare (Ctrl+click)"
                                               : "No burst around this one — select 2 to 4 photos to compare");
        return;
    }
    if (ids.size() > std::size_t(model::compare::kMaxPanes)) {
        m_library_page.say("Comparing the first 4 of " + std::to_string(ids.size()));
        ids.resize(std::size_t(model::compare::kMaxPanes));
    }
    if (m_viewer.is_open()) on_close_viewer();
    m_compare.open(ids);
    m_window_stack.set_visible_child("compare");
}

void Shell::on_close_compare() {  // handler
    const auto active = m_compare.active();
    m_compare.close();
    m_window_stack.set_visible_child("main");
    if (!active.empty()) m_library_page.select({active});
}

// ── s016: editing ───────────────────────────────────────────────────────────

void Shell::on_edit_photo() {  // handler
    if (m_viewer.is_open()) { m_viewer.begin_edit(); return; }
    if (m_photo_sel.empty()) return;
    on_view_photo(m_photo_sel.front(), false);
    m_viewer.begin_edit();
}

void Shell::on_rotate_photos(const std::vector<std::string>& ids, int q) {  // handler
    const bool ok = model::meta::rotate(m_photo_journal, m_library, ids, q);
    if (auto lg = log::get(log::Area::Shell)) lg->info("edit: rotate {} on {} photo(s) -> {}", q, ids.size(), ok);
}

void Shell::on_reset_edit(const std::vector<std::string>& ids) {  // handler
    const bool ok = model::meta::reset_develop(m_photo_journal, m_library, ids);
    if (auto lg = log::get(log::Area::Shell)) lg->info("edit: reset {} photo(s) -> {}", ids.size(), ok);
}

// The edit, at full size, as a new JPEG beside the original: "NAME (edited).jpg".
// A new file, not a change: it shows up as a photo of its own (delete it like any).
void Shell::on_save_copy(const std::string& id) {  // handler
    const auto* p = m_library.find(id);
    if (!p) return;
    std::string why;
    auto full = dev::load_full(p->path, &why);
    if (!full) { show_error("Can't read " + p->name, why.empty() ? "The file could not be opened." : why); return; }
    auto out = dev::render(full, p->develop);
    const auto [stem, ext] = model::files::split_ext(p->name);
    const auto plan = model::files::plan_renames({p}, {stem + " (edited).jpg"}, model::files::on_disk);
    if (plan.empty()) return;
    if (!dev::save(out, plan.front().to, &why)) { show_error("Can't save the edited photo", why); return; }
    if (auto lg = log::get(log::Area::Io)) lg->info("edit: saved {}", plan.front().to);
    m_library_page.say("Saved " + Glib::path_get_basename(plan.front().to));
    on_rescan();
}

// s016 -- Edit in Klimt. Klimt edits a COPY beside the original
// ("NAME (Klimt).jpg"), opened in its round-trip mode (`klimt --composix
// FILE`: Ctrl+S writes back in the file's own format). The original is never
// touched. Photos watches the copy and repaints it when Klimt saves.
//
// s023: klimt is looked for beyond PATH (model::klimt). s024 (Scott): when
// it can't be found, or won't start, a dialog offers "Locate Klimt..." --
// pick the program, the path is saved (~/.config/photos/klimt-path) and used
// from then on; the main menu's "Locate Klimt..." changes it later. Klimt's
// output goes to ~/.cache/photos/klimt.log, and if it stops with an error the
// last lines of that log are shown.
void Shell::on_edit_in_klimt(const std::string& id) {  // handler
    const auto* p = m_library.find(id);
    if (!p) return;
    const std::string klimt = model::klimt::find();
    if (klimt.empty()) {
        if (auto lg = log::get(log::Area::Io))
            for (const auto& c : model::klimt::places_looked()) lg->info("klimt: not at {}", c);
        ask_locate_klimt("Can't find Klimt",
                         "Photos looked on your PATH, in ~/.local/bin, ~/bin, /usr/local/bin and /usr/bin, and "
                         "for Klimt's desktop file. Show Photos where the klimt program is, and it will remember.",
                         [this, id] { on_edit_in_klimt(id); });
        return;
    }
    if (!model::files::on_disk(p->path)) { show_error("No file to edit", p->path + " is not on disk."); return; }
    const auto [stem, ext] = model::files::split_ext(p->name);
    const auto plan = model::files::plan_renames({p}, {stem + " (Klimt)" + ext}, model::files::on_disk);
    if (plan.empty()) return;
    const std::string copy = plan.front().to;
    try {
        Gio::File::create_for_path(p->path)->copy(Gio::File::create_for_path(copy), Gio::File::CopyFlags::NONE);
    } catch (const Glib::Error& e) {
        show_error("Can't make a copy for Klimt", e.what());
        return;
    }
    const std::string log_path = (std::filesystem::path(Glib::get_user_cache_dir()) / "photos" / "klimt.log").string();
    Glib::RefPtr<Gio::Subprocess> proc;
    try {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(log_path).parent_path(), ec);
        auto launcher = Gio::SubprocessLauncher::create(Gio::Subprocess::Flags::STDERR_MERGE);
        launcher->set_stdout_file_path(log_path);   // a file, not a pipe: Klimt may outlive Photos
        launcher->set_cwd(Glib::path_get_dirname(copy));
        proc = launcher->spawn({klimt, "--composix", copy});
    } catch (const Glib::Error& e) {
        if (auto lg = log::get(log::Area::Io)) lg->warn("klimt: {} would not start: {}", klimt, e.what());
        try { Gio::File::create_for_path(copy)->remove(); } catch (const Glib::Error&) {}
        ask_locate_klimt("Klimt won't start",
                         klimt + "\n" + std::string(e.what()) + "\n\nShow Photos another klimt program, or fix this one.",
                         [this, id] { on_edit_in_klimt(id); });
        return;
    }
    // If Klimt stops with an error, say so (and what it said); a copy it
    // never saved is taken away again.
    auto saved = std::make_shared<bool>(false);
    proc->wait_async([this, proc, klimt, log_path, copy, saved](const Glib::RefPtr<Gio::AsyncResult>& r) {
        try { proc->wait_finish(r); } catch (const Glib::Error&) { return; }
        if (proc->get_successful()) {
            if (auto lg = log::get(log::Area::Io)) lg->info("klimt: done ({})", Glib::path_get_basename(copy));
            return;
        }
        std::string said;
        {
            std::ifstream in(log_path);
            std::stringstream ss;
            ss << in.rdbuf();
            said = model::klimt::tail(ss.str(), 8);
        }
        const std::string how = proc->get_if_exited() ? "exit code " + std::to_string(proc->get_exit_status())
                                                      : "signal " + std::to_string(proc->get_term_sig());
        if (auto lg = log::get(log::Area::Io)) lg->warn("klimt: stopped with {}: {}", how, said);
        if (!*saved) {
            try { Gio::File::create_for_path(copy)->remove(); } catch (const Glib::Error&) {}
            on_rescan();
        }
        ask_locate_klimt("Klimt stopped with an error",
                         klimt + " --composix \u201c" + Glib::path_get_basename(copy) + "\u201d stopped (" + how + ")." +
                             (said.empty() ? std::string{} : "\n\n" + said) + "\n\nThe whole log: " + log_path,
                         {});
    });
    // Repaint the copy each time Klimt writes it.
    auto mon = Gio::File::create_for_path(copy)->monitor_file();
    mon->signal_changed().connect([this, copy, saved](const Glib::RefPtr<Gio::File>&, const Glib::RefPtr<Gio::File>&,
                                               Gio::FileMonitor::Event ev) {
        if (ev != Gio::FileMonitor::Event::CHANGES_DONE_HINT) return;
        *saved = true;
        if (auto* tc = ThumbCache::get()) tc->forget(copy);
        m_viewer.forget(copy);
        queue_draw();
        m_library_page.queue_draw();
        if (auto lg = log::get(log::Area::Io)) lg->info("klimt: {} saved", copy);
    });
    m_klimt_watch.push_back(mon);
    if (m_klimt_watch.size() > 16) m_klimt_watch.erase(m_klimt_watch.begin());
    if (auto lg = log::get(log::Area::Io)) lg->info("klimt: {} --composix {}", klimt, copy);
    m_library_page.say("Opened a copy in Klimt: " + Glib::path_get_basename(copy));
    on_rescan();   // the copy joins the library
}

// s024: "Can't find / won't start" with a Locate Klimt... button.
void Shell::ask_locate_klimt(const std::string& heading, const std::string& detail, std::function<void()> then) {  // helper
    auto dlg = Gtk::AlertDialog::create(heading);
    dlg->set_detail(detail);
    dlg->set_buttons({"Close", "Locate Klimt\u2026"});
    dlg->set_cancel_button(0);
    dlg->set_default_button(1);
    dlg->set_modal(true);
    dlg->choose(*this, [this, dlg, then](const Glib::RefPtr<Gio::AsyncResult>& r) {
        int choice = 0;
        try { choice = dlg->choose_finish(r); } catch (const Glib::Error&) { choice = 0; }
        if (choice == 1) on_locate_klimt(then);
    });
}

// s024: pick the klimt program; it is saved and used from then on.
void Shell::on_locate_klimt(std::function<void()> then) {  // handler: the menu's Locate Klimt..., or the dialog's
    auto dialog = Gtk::FileDialog::create();
    const auto now = model::klimt::find();
    dialog->set_title(now.empty() ? "Locate Klimt" : "Locate Klimt (now: " + now + ")");
    dialog->set_accept_label("Use this Klimt");
    dialog->set_modal(true);
    const auto home = Glib::get_home_dir();
    const auto start = !now.empty() ? Glib::path_get_dirname(now) : home + "/.local/bin";
    if (std::filesystem::is_directory(start)) dialog->set_initial_folder(Gio::File::create_for_path(start));
    dialog->open(*this, [this, dialog, then](const Glib::RefPtr<Gio::AsyncResult>& r) {
        Glib::RefPtr<Gio::File> f;
        try { f = dialog->open_finish(r); } catch (const Glib::Error&) { return; }   // cancelled
        const auto path = f ? f->get_path() : std::string{};
        if (path.empty()) return;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec) || ::access(path.c_str(), X_OK) != 0) {
            show_error("That isn't a program", path + " can't be run. Pick the klimt program itself "
                                                      "(for example ~/.local/bin/klimt).");
            return;
        }
        if (!model::klimt::save(model::klimt::saved_file(), path)) {
            show_error("Can't save the Klimt path", model::klimt::saved_file());
            return;
        }
        if (auto lg = log::get(log::Area::Io)) lg->info("klimt: located {}", path);
        m_library_page.say("Photos will open Klimt from " + path);
        if (then) then();
    });
}

void Shell::on_photo_selected(const std::vector<std::string>& ids) {  // handler: the grid's selection
    m_photo_sel = ids;
    m_library_page.say_selected(m_library, ids);
    repaint_info();   // flushes an edit typed for the last ones
}

// ── s006: the viewer ────────────────────────────────────────────────────────
// It walks the photos the grid shows now (the folder filter included), from
// the one asked for. Not a journal step: nothing changes but what is on screen.
void Shell::on_view_photo(const std::string& id, bool play) {  // handler
    const auto& ids = m_library_page.shown();
    const auto it = std::find(ids.begin(), ids.end(), id);
    if (it == ids.end()) return;
    m_viewer.open(ids, int(it - ids.begin()), play);
    m_window_stack.set_visible_child("viewer");
    // A slideshow is a full-screen thing; the viewer alone keeps the window.
    if (play && !is_fullscreen()) on_viewer_fullscreen(true);
    m_viewer.set_fullscreen_shown(is_fullscreen());
    m_viewer.grab_focus();
}

void Shell::on_close_viewer() {  // handler: Esc / the back button
    const std::string last = m_viewer.current();
    m_viewer.close();
    if (m_viewer_fullscreened) {
        unfullscreen();
        m_viewer_fullscreened = false;
    }
    m_window_stack.set_visible_child("main");
    // Come back to where you were: the photo you ended on is selected.
    if (!last.empty()) m_library_page.select({last});
}

void Shell::on_viewer_fullscreen(bool on) {  // handler: F11 / the viewer's button
    if (on == is_fullscreen()) return;
    if (on) { fullscreen(); m_viewer_fullscreened = true; }
    else    { unfullscreen(); m_viewer_fullscreened = false; }
    m_viewer.set_fullscreen_shown(on);
}

// ── s002: the info drawer ───────────────────────────────────────────────────
// Each handler is ONE verb (model::meta) -- through the journal, one step --
// and nothing else. The repaint follows from the store (queue_photos_repaint).
void Shell::on_toggle_info() {  // handler: Ctrl+I / the toolbar toggle / the drawer's x
    m_info_open = !m_info_open;
    if (m_act_info) m_act_info->change_state(m_info_open);
    // s018: no page change -- the drawer is beside every page and the viewer.
    if (m_info_open) repaint_info();
    else m_info.flush();
    apply_info_open();
    if (auto lg = log::get(log::Area::Shell)) lg->info("info drawer: {}", m_info_open ? "open" : "closed");
}

void Shell::on_info_field(const std::vector<std::string>& ids, model::meta::Field f,
                          const std::string& v) {  // handler
    const bool ok = model::meta::set_field(m_photo_journal, m_library, ids, f, v);
    if (auto lg = log::get(log::Area::Shell))
        lg->info("meta: {} on {} photo(s) -> {}", model::meta::field_name(f), ids.size(), ok ? "step" : "no change");
}

void Shell::on_info_rating(const std::vector<std::string>& ids, int n) {  // handler
    model::meta::set_rating(m_photo_journal, m_library, ids, n);
}

// s009: from the keyboard. X toggles: a selection that is all rejected
// comes back unrated, otherwise it is all rejected.
void Shell::on_rate_key(const std::vector<std::string>& ids, int n) {  // handler
    if (ids.empty()) return;
    if (n == model::meta::kRejected) {
        bool all = true;
        for (const auto& id : ids)
            if (const auto* p = m_library.find(id); p && p->rating != model::meta::kRejected) all = false;
        if (all) n = 0;
    }
    model::meta::set_rating(m_photo_journal, m_library, ids, n);
}

// ── s011: delete = to the Trash, after asking ─────────────────────────────
void Shell::on_trash_request(const std::vector<std::string>& ids_in) {  // handler
    std::vector<std::string> ids;
    for (const auto& id : ids_in)
        if (const auto* p = m_library.find(id); p && !p->path.empty()) ids.push_back(id);
    if (ids.empty() || m_confirming) return;
    if (m_fixtures) {   // made-up photos have no file to move
        show_error("These photos are made up", "Fixtures (PHOTOS_FIXTURES=1) have no files to move to the Trash.");
        return;
    }
    const auto* first = m_library.find(ids.front());
    const std::string what = ids.size() == 1 ? "\u201c" + first->name + "\u201d"
                                             : std::to_string(ids.size()) + " photos";
    auto dlg = Gtk::AlertDialog::create("Move " + what + " to the Trash?");
    dlg->set_detail(std::string(ids.size() == 1 ? "The file" : "The files") +
                    " (and any .xmp beside them) go to the desktop Trash. Ctrl+Z brings them "
                    "back; so does Restore in Files' Trash.");
    dlg->set_buttons({"Cancel", "Move to Trash"});
    dlg->set_cancel_button(0);
    dlg->set_default_button(1);
    dlg->set_modal(true);
    m_confirming = true;
    dlg->choose(*this, [this, dlg, ids](const Glib::RefPtr<Gio::AsyncResult>& r) {
        m_confirming = false;
        int choice = 0;
        try { choice = dlg->choose_finish(r); } catch (const Glib::Error&) { choice = 0; }
        if (auto lg = log::get(log::Area::Shell)) lg->info("trash: {} photo(s) -- {}", ids.size(), choice == 1 ? "yes" : "cancelled");
        if (choice == 1) trash_photos(ids);
    });
}

void Shell::trash_photos(const std::vector<std::string>& ids, bool redo) {  // helper
    TrashStep step;
    std::vector<std::string> done, failed;
    std::string why;
    for (const auto& id : ids) {
        const auto* p = m_library.find(id);
        if (!p) continue;
        try {
            Gio::File::create_for_path(p->path)->trash();
        } catch (const Glib::Error& e) {
            failed.push_back(p->name);
            why = e.what();
            continue;
        }
        step.files.push_back(p->path);
        done.push_back(id);
        // Its sidecar goes with it (any app's: it describes this photo).
        const auto side = model::xmp::sidecar_path(p->path);
        if (Glib::file_test(side, Glib::FileTest::EXISTS)) {
            try { Gio::File::create_for_path(side)->trash(); step.files.push_back(side); }
            catch (const Glib::Error&) {}
        }
    }
    if (!done.empty()) {
        // The neighbour of the first one takes the selection.
        const auto& shown = m_library_page.shown();
        std::string next;
        auto it = std::find(shown.begin(), shown.end(), done.front());
        for (auto j = it; j != shown.end(); ++j)
            if (std::find(done.begin(), done.end(), *j) == done.end()) { next = *j; break; }
        if (next.empty())
            for (auto j = std::make_reverse_iterator(it); j != shown.rend(); ++j)
                if (std::find(done.begin(), done.end(), *j) == done.end()) { next = *j; break; }
        step.photos = m_library.remove(done);
        m_trash_undo.push_back(std::move(step));
        if (!redo) {   // a new act: it joins the undo order, every redo is forgotten
            m_done.push_back(Kind::Trash);
            m_undone.clear();
            m_trash_redo.clear();
            m_file_redo.clear();
        }
        after_library_change(next.empty() ? std::vector<std::string>{} : std::vector<std::string>{next});
        if (auto lg = log::get(log::Area::Io)) lg->info("trash: moved {} photo(s)", done.size());
    }
    if (!failed.empty())
        show_error("Could not move " + std::to_string(failed.size()) +
                       (failed.size() == 1 ? " photo" : " photos") + " to the Trash",
                   failed.front() + (failed.size() > 1 ? " and others" : "") + ": " + why);
}

bool Shell::undo_trash() {  // helper
    if (m_trash_undo.empty()) return false;
    TrashStep step = std::move(m_trash_undo.back());
    m_trash_undo.pop_back();
    const std::string home = Glib::build_filename(Glib::get_user_data_dir(), "Trash");
    std::vector<std::string> missing;
    for (const auto& f : step.files) {
        const auto t = model::trash::find(f, model::trash::dirs_for(f, home, unsigned(::getuid())));
        std::string why;
        if (!t || !model::trash::restore(*t, &why)) missing.push_back(f + (why.empty() ? "" : " (" + why + ")"));
    }
    std::vector<std::string> back;
    std::vector<model::Photo> photos;
    for (auto& p : step.photos)
        if (Glib::file_test(p.path, Glib::FileTest::EXISTS)) { back.push_back(p.id); photos.push_back(p); }
    m_library.restore(std::move(photos));
    after_library_change(back);
    if (!missing.empty())
        show_error("Some files did not come back from the Trash",
                   missing.front() + (missing.size() > 1 ? " and " + std::to_string(missing.size() - 1) + " more" : "") +
                   "\nThey may have been emptied or restored already.");
    if (auto lg = log::get(log::Area::Shell)) lg->info("undo: restored {} photo(s) from the Trash", back.size());
    step.photos.erase(std::remove_if(step.photos.begin(), step.photos.end(), [&](const model::Photo& p) {
        return std::find(back.begin(), back.end(), p.id) == back.end(); }), step.photos.end());
    m_trash_redo.push_back(std::move(step));   // even if empty: it keeps the undo order's count
    update_undo_ui();
    return true;
}

bool Shell::redo_trash() {  // helper
    if (m_trash_redo.empty()) return false;
    TrashStep step = std::move(m_trash_redo.back());
    m_trash_redo.pop_back();
    std::vector<std::string> ids;
    for (const auto& p : step.photos) ids.push_back(p.id);
    const auto before = m_trash_undo.size();
    trash_photos(ids, true);                    // asked once already
    if (m_trash_undo.size() == before) m_trash_undo.push_back({});   // nothing moved: keep the count
    update_undo_ui();
    return true;
}

void Shell::after_library_change(const std::vector<std::string>& select) {  // helper
    m_library.take_reordered();
    m_photo_sel = select;
    m_library_page.show(m_library, m_folder);
    m_folders_page.show(m_library);
    m_timeline_page.show(m_library);   // s014
    m_map_page.show(m_library);        // s015
    m_dupes_page.refresh(m_library);  // s019
    m_library_page.select(select);
    if (m_viewer.is_open()) m_viewer.library_changed(m_library_page.shown());
    update_undo_ui();
}

// ── s012: albums ────────────────────────────────────────────────────────────
void Shell::on_open_album(const std::string& id) {  // handler: a sidebar album row
    if (!m_albums.find(id)) return;
    m_album = id;
    m_folder.clear();
    show_album_scope();
    // The page (and its tint) without the nav jumping to "All photos".
    m_stack.set_visible_child("library");
    set_page_tint("sky");
    if (auto lg = log::get(log::Area::Shell)) lg->info("album: {}", id);
}

void Shell::on_new_album(const std::vector<std::string>& ids) {  // handler
    const auto paths = paths_of(ids);
    const std::string title = paths.empty() ? "New album"
        : "New album with " + std::to_string(paths.size()) + (paths.size() == 1 ? " photo" : " photos");
    ask_name(title, model::album::unique_name(m_albums, ""), "Create", [this, paths](const std::string& name) {
        const auto id = model::album::create(m_album_journal, m_albums, name, paths);
        if (!id.empty() && paths.empty()) on_open_album(id);   // an empty one: show it, ready to fill
        else rebuild_album_nav();
    });
}

void Shell::on_rename_album(const std::string& id) {  // handler
    const auto* a = m_albums.find(id);
    if (!a) return;
    ask_name("Rename album", a->name, "Rename", [this, id](const std::string& name) {
        model::album::rename(m_album_journal, m_albums, id, name);
    });
}

void Shell::on_delete_album(const std::string& id) {  // handler: the photos stay; Ctrl+Z brings it back
    model::album::remove(m_album_journal, m_albums, id);
}

void Shell::on_add_to_album(const std::string& id, const std::vector<std::string>& photo_ids) {  // handler
    model::album::add(m_album_journal, m_albums, id, paths_of(photo_ids));
}

void Shell::on_take_out_of_album(const std::vector<std::string>& photo_ids) {  // handler
    if (m_album.empty()) return;
    model::album::take_out(m_album_journal, m_albums, m_album, paths_of(photo_ids));
}

// ── s013: move and rename ───────────────────────────────────────────────────
// The files move (sidecars too, all or nothing), the photos keep their ids
// and take the new paths, albums follow, the kept edits are re-saved by path.
bool Shell::do_moves(const std::vector<model::files::Move>& moves, const std::string& label, bool record) {  // helper
    if (moves.empty()) return false;
    std::string why;
    if (!model::files::apply(moves, &why)) {
        show_error("Could not " + label, why + "\nNothing was moved.");
        return false;
    }
    std::vector<std::string> ids;
    std::vector<std::pair<std::string, std::string>> from_to;
    for (const auto& m : moves) {
        if (const auto* p = m_library.find_path(m.from)) {
            ids.push_back(p->id);
            m_library.relocate(p->id, m.to);
        }
        from_to.emplace_back(m.from, m.to);
    }
    if (m_albums.rewrite_paths(from_to) > 0) m_albums.save(m_albums_file);
    model::meta::save_edits(m_library, m_edits_file);
    if (record) {
        m_file_undo.push_back({moves, label});
        m_done.push_back(Kind::Files);
        m_undone.clear();
        m_file_redo.clear();
        m_trash_redo.clear();
    }
    if (m_thumb_cache) m_thumb_cache->cancel_pending();
    after_library_change(ids);
    rebuild_album_nav();
    show_album_scope();
    m_library_page.set_photo_menu(build_photo_menu());
    if (auto lg = log::get(log::Area::Io)) lg->info("files: {} ({} file(s))", label, moves.size());
    return true;
}

bool Shell::undo_files() {  // helper
    if (m_file_undo.empty()) return false;
    auto step = std::move(m_file_undo.back());
    m_file_undo.pop_back();
    do_moves(model::files::reversed(step.moves), "undo " + step.label, false);
    m_file_redo.push_back(std::move(step));
    return true;
}

bool Shell::redo_files() {  // helper
    if (m_file_redo.empty()) return false;
    auto step = std::move(m_file_redo.back());
    m_file_redo.pop_back();
    do_moves(step.moves, step.label, false);
    m_file_undo.push_back(std::move(step));
    return true;
}

void Shell::on_rename_request(const std::vector<std::string>& ids_in) {  // handler: F2 / the menu
    std::vector<const model::Photo*> photos;
    for (const auto& id : ids_in)
        if (const auto* p = m_library.find(id); p && !p->path.empty()) photos.push_back(p);
    if (photos.empty()) return;
    if (m_fixtures) { show_error("These photos are made up", "Fixtures have no files to rename."); return; }
    std::vector<std::string> ids;
    for (const auto* p : photos) ids.push_back(p->id);
    if (photos.size() == 1) {
        const auto [stem, ext] = model::files::split_ext(photos[0]->name);
        ask_name("Rename photo", stem, "Rename", [this, ids, ext](const std::string& stem_in) {
            const auto* p = m_library.find(ids[0]);
            if (!p) return;
            const auto name = stem_in + ext;
            if (const auto bad = model::files::bad_name(name); !bad.empty()) { show_error("Can't rename", bad); return; }
            do_moves(model::files::plan_renames({p}, {name}, model::files::on_disk),
                     "Rename to \u201c" + name + "\u201d", true);
        }, [ext](const std::string& stem_in) { return stem_in + ext; });
        return;
    }
    // Several: a pattern, with a live preview of the first ones.
    auto names_for = [this, ids](const std::string& pattern) {
        std::vector<std::string> out;
        int n = 1;
        for (const auto& id : ids)
            if (const auto* p = m_library.find(id)) out.push_back(model::files::expand(pattern, *p, n++));
        return out;
    };
    ask_name("Rename " + std::to_string(ids.size()) + " photos", "{folder} {nn}", "Rename",
        [this, ids, names_for](const std::string& pattern) {
            std::vector<const model::Photo*> ps;
            for (const auto& id : ids) if (const auto* p = m_library.find(id)) ps.push_back(p);
            const auto names = names_for(pattern);
            for (const auto& n : names)
                if (const auto bad = model::files::bad_name(n); !bad.empty()) { show_error("Can't rename", bad); return; }
            do_moves(model::files::plan_renames(ps, names, model::files::on_disk),
                     "Rename " + std::to_string(ps.size()) + " photos", true);
        },
        [names_for](const std::string& pattern) {
            const auto names = names_for(pattern);
            std::string out;
            for (std::size_t i = 0; i < names.size() && i < 3; ++i) out += (i ? "\n" : "") + names[i];
            if (names.size() > 3) out += "\n\u2026";
            return out;
        },
        "{name} old name  \u00b7  {n} {nn} {nnn} number  \u00b7  {date} {time}  \u00b7  {folder}");
}

void Shell::on_move_to(const std::string& folder, const std::vector<std::string>& ids) {  // handler
    std::vector<const model::Photo*> photos;
    for (const auto& id : ids)
        if (const auto* p = m_library.find(id); p && !p->path.empty()) photos.push_back(p);
    if (photos.empty() || folder.empty()) return;
    if (m_fixtures) { show_error("These photos are made up", "Fixtures have no files to move."); return; }
    const auto moves = model::files::plan_move(photos, folder, model::files::on_disk);
    if (moves.empty()) return;
    do_moves(moves, "Move " + std::to_string(moves.size()) + (moves.size() == 1 ? " photo" : " photos") +
                        " to " + model::folder_name(folder), true);
}

void Shell::on_move_choose(const std::vector<std::string>& ids) {  // handler
    if (ids.empty()) return;
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Move to folder");
    dialog->set_accept_label("Move here");
    dialog->set_modal(true);
    if (const auto* p = m_library.find(ids.front())) dialog->set_initial_folder(Gio::File::create_for_path(p->folder));
    dialog->select_folder(*this, [this, dialog, ids](const Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            auto f = dialog->select_folder_finish(r);
            if (f && !f->get_path().empty()) on_move_to(f->get_path(), ids);
        } catch (const Glib::Error&) {}   // cancelled
    });
}

void Shell::on_show_in_files() {  // handler: the photo menu
    if (m_photo_sel.empty()) return;
    const auto* p = m_library.find(m_photo_sel.front());
    if (!p || p->path.empty()) return;
    auto launcher = Gtk::FileLauncher::create(Gio::File::create_for_path(p->path));
    launcher->open_containing_folder(*this, [launcher](const Glib::RefPtr<Gio::AsyncResult>& r) {
        try { launcher->open_containing_folder_finish(r); }
        catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Shell)) lg->warn("show in files: {}", e.what());
        }
    });
}

void Shell::on_info_add_tags(const std::vector<std::string>& ids, const std::string& raw) {  // handler
    model::meta::add_tags(m_photo_journal, m_library, ids, model::meta::split_tags(raw));
}

void Shell::on_info_remove_tag(const std::vector<std::string>& ids, const std::string& tag) {  // handler
    model::meta::remove_tag(m_photo_journal, m_library, ids, tag);
}

void Shell::on_info_revert(const std::vector<std::string>& ids) {  // handler
    model::meta::revert(m_photo_journal, m_library, ids);
}

void Shell::on_dump_registry() {  // handler: print the live widget tree
    // The debuggability payoff, on demand. Same call works from a gdb prompt.
    registry::dump();
}

void Shell::on_shortcuts() {  // handler: open the keyboard reference
    // Same lifetime stone as About: build once, re-present. The window's CONTENT
    // is not written here -- it renders by walking model::shortcut_registry(),
    // the same list bind_accelerators() wires from, so the two can't drift.
    if (!m_shortcuts) m_shortcuts = std::make_unique<ShortcutsDialog>();
    m_shortcuts->show(*this);
}

// s022: the Colours window (patterned on pmgr's): applies on click, saves at once.
void Shell::on_colours() {  // handler
    if (!m_colours) {
        m_colours = std::make_unique<ColourWindow>(*this, m_colour);
        m_colours->on_pick = [this](const model::colour::Settings& s) {
            m_colour = s;
            apply_colour();
            if (!model::colour::save(colour_file(), m_colour))
                if (auto lg = log::get(log::Area::Shell)) lg->warn("could not save '{}'", colour_file());
        };
    }
    m_colours->present();
}

std::string Shell::colour_file() {  // helper
    return (std::filesystem::path(Glib::get_user_config_dir()) / "photos" / "colours.json").string();
}

void Shell::set_page_tint(const std::string& tint) {  // helper
    m_tint = tint;
    apply_colour();
}

void Shell::apply_colour() {  // helper: the window's tint class, and the generated rules
    const auto cls = model::colour::css_class(m_colour, m_tint);
    if (cls != m_tint_class) {
        if (!m_tint_class.empty()) remove_css_class(m_tint_class);
        if (!cls.empty()) add_css_class(cls);
        m_tint_class = cls;
    }
    if (m_colour.brightness != 0) add_css_class("shade");
    else remove_css_class("shade");
    const auto css = model::colour::css(m_colour);
    if (!m_colour_css && !css.empty()) {
        m_colour_css = Gtk::CssProvider::create();
        Gtk::StyleContext::add_provider_for_display(get_display(), m_colour_css,
                                                    GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    }
    if (m_colour_css) m_colour_css->load_from_data(css);
}

void Shell::on_about() {  // handler: open the About window (dialog-lifetime exemplar)
    // Lazily build once, then re-present. Hide-on-close singleton (CANON:
    // "Lifetime shape is design") -- the X hides it, so one instance lives for
    // the session and its named children never re-register.
    if (!m_about) m_about = std::make_unique<AboutWindow>(*this);
    m_about->present();
}

}  // namespace photos

// ── s003 -- the folder scan ──────────────────────────────────────────────────

namespace photos {

void Shell::on_add_folder() {  // handler: pick a folder, add it to the list, scan
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Add a folder to the library");
    dialog->set_modal(true);
    if (!m_roots.empty()) dialog->set_initial_folder(Gio::File::create_for_path(m_roots.back()));
    dialog->select_folder(*this, [this, dialog](const Glib::RefPtr<Gio::AsyncResult>& result) {
        try {
            auto file = dialog->select_folder_finish(result);
            if (!file || file->get_path().empty()) return;
            const auto path = file->get_path();
            const auto home = Glib::get_home_dir();
            const auto r = model::add_root(m_roots, path);
            using R = model::AddRoot::Result;
            if (r.result == R::Already || r.result == R::Covered) {
                // Nothing to scan: say why, on the page that shows the list.
                m_folders_page.say(model::tilde(path, home) + (r.result == R::Already
                    ? " is already in the library"
                    : " is already included in " + model::tilde(r.covered_by, home)));
                show_page("folders");
                return;
            }
            save_folders();
            if (auto lg = log::get(log::Area::Io))
                lg->info("folders: + {} ({} absorbed)", path, r.absorbed.size());
            m_fixtures = false;
            show_roots();
            start_scan();
        } catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Io)) lg->info("add folder: dialog dismissed ({})", e.what());
        }
    });
}

// Not an undo step, like Open: it changes which part of the disk is shown,
// not a photo. Nothing on disk is touched; Add folder brings it back.
void Shell::on_remove_folder(const std::string& path) {  // handler: a chip's x
    if (!model::remove_root(m_roots, path)) return;
    save_folders();
    if (auto lg = log::get(log::Area::Io)) lg->info("folders: - {}", path);
    show_roots();
    start_scan();
}

// s008: the card's x. Not an undo step (same call as removing a folder, s007);
// the hidden-folders pill on the Folders page brings it back.
void Shell::on_hide_folder(const std::string& path) {  // handler
    if (!model::hide_folder(m_hidden, path)) return;
    save_folders();
    if (auto lg = log::get(log::Area::Io)) lg->info("folders: hide {}", path);
    if (m_folder == path) m_folder.clear();
    show_roots();
    start_scan();
}

void Shell::on_unhide_folder(const std::string& path) {  // handler: "" = all
    if (path.empty()) m_hidden.clear();
    else if (!model::unhide_folder(m_hidden, path)) return;
    save_folders();
    if (auto lg = log::get(log::Area::Io)) lg->info("folders: show {}", path.empty() ? "all" : path);
    show_roots();
    start_scan();
}

void Shell::on_rescan() {  // handler: F5
    if (m_fixtures) return;
    start_scan();
}

// The worker's result, on the UI thread. A newer scan wins: an older result
// that arrives late is dropped by its number.
void Shell::on_scan_done() {  // handler
    std::vector<model::Photo> found;
    std::string what;
    {
        std::lock_guard lk(m_scan_mu);
        if (m_scan_got != m_scan_gen) return;
        found.swap(m_scan_photos);
        what = m_scan_what;
    }
    const auto n = found.size();
    m_library.load(model::ListSource{what, std::move(found)});
    // s005: the sidecars as the scan read them -- what is on disk now.
    m_sidecars.reset(m_library);
    // The kept metadata edits match by path (s002); loading them is not a step.
    const int edited = model::meta::load_edits(m_library, m_edits_file);
    // Edits kept from before s005 (or for a photo whose folder was read-only)
    // go into sidecars now where they can.
    if (edited > 0) sync_sidecars();
    // Journal steps and the selection name photo ids from the old library.
    // s012: so do the trash steps; album steps name paths and stay.
    m_photo_journal.clear();
    m_photo_kept = m_photo_journal.kept();
    m_trash_undo.clear();
    m_trash_redo.clear();
    m_file_undo.clear();   // s013: they name photo ids of the old library
    m_file_redo.clear();
    std::erase_if(m_done, [](Kind k) { return k != Kind::Albums; });
    std::erase_if(m_undone, [](Kind k) { return k != Kind::Albums; });
    m_photo_sel.clear();
    m_folder.clear();
    if (m_thumb_cache) m_thumb_cache->cancel_pending();
    m_library_page.show(m_library, m_folder);
    show_roots();   // s007: the chips' counts (s008: first -- the cards ask which are roots)
    m_folders_page.show(m_library);
    m_timeline_page.show(m_library);   // s014
    m_map_page.show(m_library);        // s015
    m_dupes_page.refresh(m_library);  // s019
    repaint_info();
    // s013: the photo menu's "Move to" lists the folders found.
    m_library_page.set_photo_menu(build_photo_menu());
    // s006: a rescan under the viewer drops what went and keeps your place.
    if (m_viewer.is_open()) m_viewer.library_changed(m_library_page.shown());
    if (m_roots.empty()) {
        m_library_page.say("No folders yet — add one (Ctrl+Shift+O)");
        m_folders_page.say("No folders yet — add one to see its photos");
    } else if (n == 0) {
        m_library_page.say("No photos in " + what + " — add another folder (Ctrl+Shift+O)");
    }
    update_undo_ui();
    if (auto lg = log::get(log::Area::Io)) lg->info("scan: {} photo(s) in {} ({} edited)", n, what, edited);
}

}  // namespace photos

// ── Undo / Redo: the photos' journal (s010: the only one left) ────────────────
namespace photos {

void Shell::on_undo() {  // handler: take the newest step back -- whichever kind it is
    m_info.flush();   // a half-typed field is a step first
    if (m_done.empty()) return;
    const Kind k = m_done.back();
    m_done.pop_back();
    m_undone.push_back(k);
    switch (k) {
    case Kind::Trash: undo_trash(); break;
    case Kind::Files: undo_files(); break;
    case Kind::Albums: {
        const auto r = m_album_journal.undo();
        if (auto lg = log::get(log::Area::Shell)) lg->info("undo (albums): {}", r.label);
        break;
    }
    case Kind::Photos: {
        const auto r = m_photo_journal.undo();
        if (!r.done) break;
        m_photo_sel = r.selection;
        queue_photos_repaint();
        if (auto lg = log::get(log::Area::Shell)) lg->info("undo (photos): {}", r.label);
        break;
    }
    }
    update_undo_ui();
}

void Shell::on_redo() {  // handler: put the newest undone step back
    if (m_undone.empty()) return;
    const Kind k = m_undone.back();
    m_undone.pop_back();
    m_done.push_back(k);
    switch (k) {
    case Kind::Trash: redo_trash(); break;
    case Kind::Files: redo_files(); break;
    case Kind::Albums: {
        const auto r = m_album_journal.redo();
        if (auto lg = log::get(log::Area::Shell)) lg->info("redo (albums): {}", r.label);
        break;
    }
    case Kind::Photos: {
        const auto r = m_photo_journal.redo();
        if (!r.done) break;
        m_photo_sel = r.selection;
        queue_photos_repaint();
        if (auto lg = log::get(log::Area::Shell)) lg->info("redo (photos): {}", r.label);
        break;
    }
    }
    update_undo_ui();
}

}  // namespace photos
