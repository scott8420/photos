#pragma once
// ColourWindow -- s022. Pick the window colours (patterned on pmgr's).
//
// "Each page its own" (the default Rouster look), the twelve tints for every
// page, or Custom with a colour button for any colour at all; and a
// Brightness slider for how light or dark the background is. A click applies
// at once (on_pick) and the Shell saves it; there is no OK. Built once,
// hidden on close, like About.

#include "model/Colour.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/colordialogbutton.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/scale.h>
#include <gtkmm/window.h>

#include <functional>
#include <vector>

namespace photos {

class ColourWindow : public Gtk::Window {
public:
    ColourWindow(Gtk::Window& parent, const model::colour::Settings& now);
    ~ColourWindow() override;

    // Called with the new choice every time it changes.
    std::function<void(const model::colour::Settings&)> on_pick;

private:
    void choose(const model::colour::Settings& s);   // mark the swatch, tell on_pick
    void mark();                                      // the chosen swatch gets .chosen

    model::colour::Settings m_now;
    std::vector<std::pair<std::string, Gtk::Button*>> m_swatches;   // tint name -> button
    Gtk::DrawingArea* m_custom_paint = nullptr;
    Gtk::ColorDialogButton* m_custom_button = nullptr;
    Gtk::Label* m_custom_hex = nullptr;
    Gtk::Scale* m_scale = nullptr;
};

}  // namespace photos
