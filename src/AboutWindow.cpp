#include "AboutWindow.hpp"
#include "widgets/Widgets.hpp"
#include "Registry.hpp"
#include "model/About.hpp"

#include <gtkmm/box.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/enums.h>
#include <gtkmm/linkbutton.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/stack.h>
#include <gtkmm/stackswitcher.h>
#include <gtkmmconfig.h>
#include <glibmm/markup.h>
#include <gtk/gtk.h>
#include <spdlog/version.h>

#include <map>

// AboutWindow.cpp -- see the header.

namespace photos {

namespace ab = model::about;

namespace {

#ifndef PHOTOS_VERSION
#define PHOTOS_VERSION "dev"
#endif

std::string dot(unsigned a, unsigned b, unsigned c) {
    return std::to_string(a) + "." + std::to_string(b) + "." + std::to_string(c);
}

// The versions this build can see: run-time for GTK and GLib, built-against
// for the rest.
std::map<std::string, std::string> versions() {
    std::map<std::string, std::string> v;
    v["gtk"] = dot(gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
    v["gtkmm"] = dot(GTKMM_MAJOR_VERSION, GTKMM_MINOR_VERSION, GTKMM_MICRO_VERSION);
    v["glib"] = dot(glib_major_version, glib_minor_version, glib_micro_version);
    v["spdlog"] = dot(SPDLOG_VER_MAJOR, SPDLOG_VER_MINOR, SPDLOG_VER_PATCH);
    v["json"] = ab::json_version();
#ifdef PHOTOS_HAVE_SHUMATE
#ifdef PHOTOS_SHUMATE_VERSION
    v["shumate"] = PHOTOS_SHUMATE_VERSION;
#else
    v["shumate"] = "built in";
#endif
#else
    v["shumate"] = "not in this build";
#endif
    return v;
}

Gtk::Label* label(const std::string& markup, std::initializer_list<const char*> classes = {}) {
    auto* l = Gtk::make_managed<Gtk::Label>();
    l->set_markup(markup);
    l->set_xalign(0.0f);
    l->set_wrap(true);
    l->set_selectable(false);
    for (auto c : classes) l->add_css_class(c);
    return l;
}

std::string esc(const std::string& s) { return Glib::Markup::escape_text(s); }

// A tab: a scrolled column of rows.
Gtk::Box* tab(Gtk::Stack& stack, const char* name, const char* title) {
    auto* col = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 14);
    col->set_margin(22);
    auto* sc = Gtk::make_managed<Gtk::ScrolledWindow>();
    sc->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    sc->set_child(*col);
    stack.add(*sc, name, title);
    return col;
}

}  // namespace

AboutWindow::AboutWindow(Gtk::Window& parent) {
    set_name("shell.about");
    registry::add("shell.about", this);

    set_title("About Photos");
    set_modal(true);
    set_resizable(false);
    set_default_size(540, 500);
    set_transient_for(parent);
    set_hide_on_close(true);   // singleton: X hides, never destructs mid-session
    add_css_class("about-window");

    auto* stack = Gtk::make_managed<Gtk::Stack>();
    stack->set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    stack->set_vexpand(true);
    auto* tabs = Gtk::make_managed<Gtk::StackSwitcher>();
    tabs->set_stack(*stack);

    auto* hb = Gtk::make_managed<Gtk::HeaderBar>();
    hb->set_show_title_buttons(true);
    hb->set_title_widget(*tabs);
    set_titlebar(*hb);

    // ── About ──
    {
        auto* page = Gtk::make_managed<widgets::Box>(
            widgets::unregistered, "shell.about.page", Gtk::Orientation::VERTICAL);
        page->set_spacing(10);
        page->set_margin(28);
        page->set_valign(Gtk::Align::CENTER);
        auto* logo = Gtk::make_managed<widgets::Image>(widgets::unregistered, "shell.about.logo");
        logo->set_from_icon_name("photos-logo-symbolic");
        logo->set_pixel_size(88);
        page->append(*logo);
        auto* name = Gtk::make_managed<widgets::Label>(widgets::unregistered, "shell.about.name");
        name->set_markup("<span size='xx-large' weight='bold'>Photos</span>");
        page->append(*name);
        auto* ver = Gtk::make_managed<widgets::Label>(widgets::unregistered, "shell.about.version",
                                                      std::string("Version ") + PHOTOS_VERSION);
        ver->add_css_class("about-version");
        ver->set_halign(Gtk::Align::CENTER);
        page->append(*ver);
        auto* tagline = Gtk::make_managed<widgets::Label>(
            widgets::unregistered, "shell.about.tagline",
            "Your photos, by folder, date and place: rate, tag, find, edit, compare, "
            "clean up duplicates, import and export.");
        tagline->set_wrap(true);
        tagline->set_justify(Gtk::Justification::CENTER);
        tagline->set_max_width_chars(46);
        tagline->add_css_class("dim-label");
        page->append(*tagline);
        auto* link = Gtk::make_managed<Gtk::LinkButton>("https://github.com/scott8420/photos", "github.com/scott8420/photos");
        link->set_halign(Gtk::Align::CENTER);
        page->append(*link);
        auto* copy = Gtk::make_managed<widgets::Label>(widgets::unregistered, "shell.about.copyright",
                                                       ab::copyright() + "\n" + ab::app_license());
        copy->set_wrap(true);
        copy->set_justify(Gtk::Justification::CENTER);
        copy->set_max_width_chars(46);
        copy->add_css_class("dim-label");
        copy->add_css_class("caption");
        page->append(*copy);
        stack->add(*page, "about", "About");
    }

    // ── Credits ──
    {
        auto* col = tab(*stack, "credits", "Credits");
        for (const auto& c : ab::credits()) {
            auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
            row->append(*label("<b>" + esc(c.role) + "</b>", {"dim-label", "caption"}));
            row->append(*label(esc(c.who)));
            col->append(*row);
        }
    }

    // ── Inclusions ──
    {
        auto* col = tab(*stack, "inclusions", "Inclusions");
        col->append(*label("Photos is built on these libraries. Each keeps its own licence; "
                           "the LGPL ones are linked as shared system libraries, so you can "
                           "swap in your own build of them.", {"dim-label"}));
        const auto v = versions();
        for (const auto& in : ab::inclusions()) {
            auto* card = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 3);
            card->add_css_class("about-card");
            auto* head = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
            std::string title = "<b>" + esc(in.name) + "</b>";
            if (auto it = v.find(in.key); !in.key.empty() && it != v.end())
                title += "  <span alpha='70%'>" + esc(it->second) + "</span>";
            auto* t = label(title);
            t->set_hexpand(true);
            head->append(*t);
            auto* lic = Gtk::make_managed<Gtk::Label>(in.license);
            lic->add_css_class("about-license");
            lic->set_valign(Gtk::Align::CENTER);
            head->append(*lic);
            card->append(*head);
            std::string what = in.what;
            if (in.optional) what += " · optional";
            if (in.bundled) what += " · included in the source";
            card->append(*label(esc(what), {"dim-label"}));
            auto* url = Gtk::make_managed<Gtk::LinkButton>(in.url, in.url);
            url->set_halign(Gtk::Align::START);
            url->add_css_class("about-link");
            card->append(*url);
            col->append(*card);
        }
    }

    // ── Acknowledgments ──
    {
        auto* col = tab(*stack, "thanks", "Acknowledgments");
        for (const auto& t : ab::acknowledgments()) {
            auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
            row->append(*label("<b>" + esc(t.who) + "</b>"));
            row->append(*label(esc(t.why), {"dim-label"}));
            col->append(*row);
        }
    }

    auto* body = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL);
    body->append(*stack);
    auto* close_btn = Gtk::make_managed<widgets::Button>(
        widgets::unregistered, "shell.about.close", "Close");
    close_btn->add_css_class("suggested-action");
    close_btn->set_halign(Gtk::Align::END);
    close_btn->set_margin(14);
    close_btn->signal_clicked().connect([this]() { close(); });
    body->append(*close_btn);
    set_child(*body);
}

AboutWindow::~AboutWindow() {
    registry::remove(this);
}

}  // namespace photos
