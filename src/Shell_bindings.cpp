#include "Shell.hpp"
#include "Log.hpp"

#include <giomm/simpleactiongroup.h>
#include <gtkmm/eventcontrollerkey.h>
#include <glibmm/variant.h>

#include <filesystem>

// Shell_bindings.cpp -- BINDINGS. What's wired to what: the win.* actions and
// (where a keystroke must survive focus) the window's own keys. No slot bodies here -- those are handlers; this file only wires.

namespace photos {

void Shell::bind_actions() {  // bindings: the win.* actions + the window keys
    // Plain win.* actions -> handler bodies (Shell_handlers.cpp). Keys come
    // from model::shortcut_registry.
    add_action("add-folder", sigc::mem_fun(*this, &Shell::on_add_folder));   // s007 (s003: choose-folder)
    add_action("rescan",        sigc::mem_fun(*this, &Shell::on_rescan));          // s003
    add_action("dump-registry", sigc::mem_fun(*this, &Shell::on_dump_registry));
    add_action("locate-klimt",  [this] { on_locate_klimt(); });   // s024
    add_action("colours",       sigc::mem_fun(*this, &Shell::on_colours));
    add_action("about",         sigc::mem_fun(*this, &Shell::on_about));
    add_action("shortcuts",     sigc::mem_fun(*this, &Shell::on_shortcuts));
    add_action("quit",          [this]() { close(); });

    // Undo / Redo (the photos' journal) are held so update_undo_ui can grey
    // and re-label them.
    m_act_undo = add_action("undo", sigc::mem_fun(*this, &Shell::on_undo));
    m_act_redo = add_action("redo", sigc::mem_fun(*this, &Shell::on_redo));

    // ── s002: the photos' journal (the info drawer's edits) ─────────────────
    // The door, the selection, the repaint -- and every change to the journal (a step, an undo, a redo) saves the edits.
    m_library.set_door([this] { return m_photo_journal.open(); });
    m_library.set_on_change([this] { queue_photos_repaint(); });
    m_photo_journal.set_selection_source([this] { return m_photo_sel; });
    m_photo_journal.set_on_change([this] {
        // s012: a NEW step joins the one undo order and forgets every redo.
        if (m_photo_journal.kept() > m_photo_kept) {
            m_photo_kept = m_photo_journal.kept();
            m_done.push_back(Kind::Photos);
            m_undone.clear();
            m_trash_redo.clear();
            m_file_redo.clear();
        }
        update_undo_ui();
        if (!model::meta::save_edits(m_library, m_edits_file))
            if (auto lg = log::get(log::Area::Shell)) lg->warn("metadata: could not save '{}'", m_edits_file);
        sync_sidecars();   // s005: and beside the photos, as .xmp
    });
    // s011 -- the photo menu's actions (they act on the selection).
    add_action("view-selected", [this] {
        if (!m_photo_sel.empty()) on_view_photo(m_photo_sel.front(), false);
    });
    add_action("slideshow-selected", [this] {
        if (!m_photo_sel.empty()) on_view_photo(m_photo_sel.front(), true);
    });
    add_action_with_parameter("rate", Glib::VARIANT_TYPE_INT32, [this](const Glib::VariantBase& v) {
        const int n = Glib::VariantBase::cast_dynamic<Glib::Variant<int>>(v).get();
        on_rate_key(m_photo_sel, n);
    });
    add_action("reject", [this] { on_rate_key(m_photo_sel, model::meta::kRejected); });
    add_action("show-in-files", sigc::mem_fun(*this, &Shell::on_show_in_files));
    add_action("trash-photos", [this] { on_trash_request(m_photo_sel); });
    // s012 -- albums: the store's door, its journal, saving, the sidebar.
    m_albums.set_door([this] { return m_album_journal.open(); });
    m_album_journal.set_on_change([this] {
        if (m_album_journal.kept() > m_album_kept) {
            m_album_kept = m_album_journal.kept();
            m_done.push_back(Kind::Albums);
            m_undone.clear();
            m_trash_redo.clear();
            m_file_redo.clear();
        }
        if (!m_albums.save(m_albums_file))
            if (auto lg = log::get(log::Area::Shell)) lg->warn("albums: could not save '{}'", m_albums_file);
        if (!m_album.empty() && !m_albums.find(m_album)) m_album.clear();   // it was deleted (or undone away)
        rebuild_album_nav();
        show_album_scope();
        m_library_page.set_photo_menu(build_photo_menu());
        update_undo_ui();
    });
    add_action_with_parameter("album-add", Glib::VARIANT_TYPE_STRING, [this](const Glib::VariantBase& v) {
        on_add_to_album(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(v).get(), m_photo_sel);
    });
    // s013 -- move and rename.
    add_action("rename-photos", [this] { on_rename_request(m_photo_sel); });
    add_action("show-on-map", [this] { on_show_on_map(); });   // s015
    // s016: editing (the viewer's photo when it is open, else the selection).
    auto target = [this]() -> std::vector<std::string> {
        if (m_viewer.is_open() && !m_viewer.current().empty()) return {m_viewer.current()};
        return m_photo_sel;
    };
    add_action("edit-photo", [this] { on_edit_photo(); });
    add_action("compare", [this] { on_compare(); });   // s017
    add_action("import", [this] { on_import(); });     // s020
    add_action("export", [this] { on_export(); });     // s020
    add_action("rotate-left", [this, target] { on_rotate_photos(target(), -1); });
    add_action("rotate-right", [this, target] { on_rotate_photos(target(), 1); });
    add_action("reset-edit", [this, target] { on_reset_edit(target()); });
    add_action("save-copy", [this, target] { const auto t = target(); if (!t.empty()) on_save_copy(t.front()); });
    add_action("edit-in-klimt", [this, target] { const auto t = target(); if (!t.empty()) on_edit_in_klimt(t.front()); });
    add_action("find", [this] {   // s014: Ctrl+F
        if (m_window_stack.get_visible_child_name() == "viewer") on_close_viewer();
        show_page("library");
        m_library_page.focus_search();
    });
    add_action_with_parameter("move-to", Glib::VARIANT_TYPE_STRING, [this](const Glib::VariantBase& v) {
        on_move_to(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(v).get(), m_photo_sel);
    });
    add_action("move-choose", [this] { on_move_choose(m_photo_sel); });
    add_action("album-new-from-selection", [this] { on_new_album(m_photo_sel); });
    add_action("album-new", [this] { on_new_album({}); });
    add_action("album-take-out", [this] { on_take_out_of_album(m_photo_sel); });
    add_action_with_parameter("album-rename", Glib::VARIANT_TYPE_STRING, [this](const Glib::VariantBase& v) {
        on_rename_album(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(v).get());
    });
    add_action_with_parameter("album-delete", Glib::VARIANT_TYPE_STRING, [this](const Glib::VariantBase& v) {
        on_delete_album(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(v).get());
    });
    m_act_info = add_action_bool("toggle-info", sigc::mem_fun(*this, &Shell::on_toggle_info), false);

    // ── Ctrl+Z from ANYWHERE but a text box ─────────────────────────────────
    // NOT an accelerator: a set_accels_for_action chord fires before the
    // focused widget, so it would take Ctrl+Z away from every Entry and
    // TextView (jot s016c met that with Ctrl+Delete). Instead the WINDOW
    // hears it in the BUBBLE phase -- only keys nothing else took -- and lets
    // a text box keep its own even when it had nothing to undo. Binding undo
    // to one widget's focus is the other trap: after a menu closes, or the
    // focused row is rebuilt away, the keyboard is nowhere and Ctrl+Z is dead
    // (jot s046a: "undo a delete" did nothing). The registry carries these as
    // doc-only rows for that reason.
    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint keyval, guint, Gdk::ModifierType state) {
            const auto mods = state & (Gdk::ModifierType::CONTROL_MASK |
                                       Gdk::ModifierType::SHIFT_MASK |
                                       Gdk::ModifierType::ALT_MASK);
            const auto CTRL  = Gdk::ModifierType::CONTROL_MASK;
            const auto SHIFT = Gdk::ModifierType::SHIFT_MASK;
            const char* act = nullptr;
            if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == CTRL)               act = "win.undo";
            else if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == (CTRL | SHIFT)) act = "win.redo";
            else if ((keyval == GDK_KEY_y || keyval == GDK_KEY_Y) && mods == CTRL)          act = "win.redo";
            // s009: rating keys on the grid (the viewer has its own, below).
            // Bubble phase and never in a text box, so typing a 3 in the
            // drawer's title stays a 3.
            // s016: Shift+R rotates left (a capital R).
            if (!act && mods == SHIFT && (keyval == GDK_KEY_R) && !focus_is_text() && !m_viewer.is_open() &&
                m_stack.get_visible_child_name() == "library" && !m_photo_sel.empty()) {
                on_rotate_photos(m_photo_sel, -1);
                return true;
            }
            if (!act && mods == Gdk::ModifierType{} && !focus_is_text() && !m_viewer.is_open() &&
                m_stack.get_visible_child_name() == "library" && !m_photo_sel.empty()) {
                int n = 0;
                if (rating_key(keyval, n)) {
                    on_rate_key(m_photo_sel, n);
                    return true;
                }
                // s011: Delete -> "Move to the Trash?" (bubble phase: a text
                // box keeps its own Delete).
                if (keyval == GDK_KEY_r) { on_rotate_photos(m_photo_sel, 1); return true; }    // s016
                if (keyval == GDK_KEY_e) { on_edit_photo(); return true; }
                if (keyval == GDK_KEY_c) { on_compare(); return true; }   // s017
                if (keyval == GDK_KEY_F2) {   // s013
                    on_rename_request(m_photo_sel);
                    return true;
                }
                if (keyval == GDK_KEY_Delete || keyval == GDK_KEY_KP_Delete) {
                    on_trash_request(m_photo_sel);
                    return true;
                }
            }
            if (!act || focus_is_text()) return false;
            if (auto lg = log::get(log::Area::Shell)) lg->info("window key -> {}", act);
            activate_action(act);   // the FULL name: "undo" alone would do nothing
            return true;
        }, false);
    add_controller(keys);

    // s006 -- the viewer's keys. CAPTURE phase on the window, so they reach
    // the viewer wherever the focus is; only while the viewer is the window.
    // Keys it does not take (Ctrl+Q, Ctrl+I, ...) carry on as usual.
    auto view_keys = Gtk::EventControllerKey::create();
    view_keys->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    view_keys->signal_key_pressed().connect(
        [this](guint keyval, guint, Gdk::ModifierType state) {
            if (m_compare.is_open()) return m_compare.handle_key(keyval, state);   // s017
            if (!m_viewer.is_open()) return false;
            return m_viewer.handle_key(keyval, state);
        }, false);
    add_controller(view_keys);
    update_undo_ui();
}

}  // namespace photos
