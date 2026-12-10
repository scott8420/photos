#pragma once
#include <gtkmm/window.h>

// ─────────────────────────────────────────────────────────────────────────────
// AboutWindow -- About Photos. s021: four tabs in the title bar (a
// Gtk::StackSwitcher): About (name, version, what it is, copyright), Credits,
// Inclusions (every library Photos is built on, its version and licence) and
// Acknowledgments. The lists are model/About (GTK-free, held by the selftest);
// this window only lays them out and fills in the versions it can see.
//
// Lifetime is unchanged from the Cairn seed: a custom Gtk::Window (Gtk::
// AboutDialog is deprecated in GTK4), a hide-on-close singleton the Shell
// builds once and presents again.
// ─────────────────────────────────────────────────────────────────────────────
namespace photos {

class AboutWindow : public Gtk::Window {
public:
    explicit AboutWindow(Gtk::Window& parent);
    ~AboutWindow() override;
};

}  // namespace photos
