#include "MapPage.hpp"
#include "Thumbnail.hpp"

#include <gtkmm/button.h>
#include <gtkmm/label.h>
#include <gtkmm/overlay.h>
#include <glibmm/main.h>

#include <cmath>

#ifdef PHOTOS_HAVE_SHUMATE
// libshumate 1.2's shumate-location.h names a parameter `this` (fine in C,
// a keyword in C++). Renamed for the include only; newer releases fixed it.
#define this self_
#include <shumate/shumate.h>
#undef this
#endif

// MapPage.cpp -- the Map page. See the header.

namespace photos {

namespace geo = model::geo;

#ifdef PHOTOS_HAVE_SHUMATE
struct MapPage::Tiles {
    ShumateSimpleMap*         map = nullptr;
    ShumateMarkerLayer*       layer = nullptr;
    ShumateMapSourceRegistry* registry = nullptr;
    gulong                    zoom_handler = 0;
    ShumateViewport* viewport() const { return shumate_simple_map_get_viewport(map); }
};

namespace {
void on_zoom(GObject*, GParamSpec*, gpointer self) { static_cast<MapPage*>(self)->zoom_changed(); }
}
#endif

bool MapPage::has_tiles() {
#ifdef PHOTOS_HAVE_SHUMATE
    return true;
#else
    return false;
#endif
}

MapPage::MapPage(std::string_view name)
    : widgets::Box(name, Gtk::Orientation::VERTICAL, 0),
      m_header("map.header", Gtk::Orientation::VERTICAL, 4),
      m_title("map.title", "Map"),
      m_sub("map.sub")
#ifndef PHOTOS_HAVE_SHUMATE
      , m_scroll("map.scroll"), m_cards("map.cards")
#endif
{
    m_header.add_css_class("lib-header");
    m_title.set_xalign(0.0f);
    m_title.add_css_class("hero-title");
    m_sub.set_xalign(0.0f);
    m_sub.add_css_class("hero-sub");
    m_sub.set_ellipsize(Pango::EllipsizeMode::END);
    m_header.append(m_title);
    m_header.append(m_sub);
    append(m_header);

#ifdef PHOTOS_HAVE_SHUMATE
    m_tiles = std::make_unique<Tiles>();
    auto& t = *m_tiles;
    t.map = shumate_simple_map_new();
    t.registry = shumate_map_source_registry_new_with_defaults();
    if (auto* src = shumate_map_source_registry_get_by_id(t.registry, SHUMATE_MAP_SOURCE_OSM_MAPNIK))
        shumate_simple_map_set_map_source(t.map, src);
    t.layer = shumate_marker_layer_new(t.viewport());
    shumate_simple_map_add_overlay_layer(t.map, SHUMATE_LAYER(t.layer));
    t.zoom_handler = g_signal_connect(t.viewport(), "notify::zoom-level", G_CALLBACK(on_zoom), this);
    auto* w = Gtk::manage(Glib::wrap(GTK_WIDGET(t.map)));
    w->set_name("map.map");
    w->add_css_class("photo-map");
    w->set_vexpand(true);
    w->set_hexpand(true);
    append(*w);
#else
    m_cards.add_css_class("lib-grid");
    m_cards.set_selection_mode(Gtk::SelectionMode::NONE);
    m_cards.set_homogeneous(true);
    m_cards.set_max_children_per_line(12);
    m_cards.set_valign(Gtk::Align::START);
    m_scroll.set_child(m_cards);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    m_scroll.set_vexpand(true);
    append(m_scroll);
#endif
}

MapPage::~MapPage() {
#ifdef PHOTOS_HAVE_SHUMATE
    if (m_tiles->zoom_handler) g_signal_handler_disconnect(m_tiles->viewport(), m_tiles->zoom_handler);
    if (m_tiles->registry) g_object_unref(m_tiles->registry);
#endif
}

// A pin: the newest photo's thumbnail, round, with the count on it. A button,
// so a click (or Enter) opens it.
Gtk::Widget* MapPage::make_pin(const geo::Pin& pin, int size) {
    const auto* first = m_lib ? m_lib->find(pin.ids.front()) : nullptr;
    auto b = Gtk::make_managed<Gtk::Button>();
    b->add_css_class("map-pin");
    b->set_has_frame(false);
    b->set_tooltip_text((pin.place.empty() ? geo::coords(pin.lat, pin.lon) : pin.place) + "  ·  " +
                        std::to_string(pin.ids.size()) + (pin.ids.size() == 1 ? " photo" : " photos"));
    auto ov = Gtk::make_managed<Gtk::Overlay>();
    if (first) {
        auto t = Gtk::make_managed<Thumbnail>(*first, size);
        t->add_css_class("pin-thumb");
        ov->set_child(*t);
    }
    if (pin.ids.size() > 1) {
        auto n = Gtk::make_managed<Gtk::Label>(std::to_string(pin.ids.size()));
        n->add_css_class("pin-count");
        n->set_halign(Gtk::Align::END);
        n->set_valign(Gtk::Align::START);
        ov->add_overlay(*n);
    }
    b->set_child(*ov);
    b->signal_clicked().connect([this, pin] { if (on_open) on_open(pin); });
    return b;
}

void MapPage::show(const model::Library& lib) {
    m_lib = &lib;
    m_located.clear();
    int without = 0;
    for (const auto& p : lib.photos()) {
        if (geo::located(p)) m_located.push_back(&p);
        else ++without;
    }
    const auto n = m_located.size();
    std::string sub = n == 0 ? std::string("No photos with a location yet")
                             : std::to_string(n) + (n == 1 ? " photo" : " photos") + " with a location";
    if (without) sub += "  ·  " + std::to_string(without) + " without";
    if (n) sub += "  ·  click a pin to see its photos";
    if (!has_tiles()) sub += "  ·  (install libshumate for the map itself)";
    m_sub.set_text(sub);
#ifdef PHOTOS_HAVE_SHUMATE
    if (!m_fitted && n) {
        const int w = get_width() > 0 ? get_width() : 900, h = get_height() > 0 ? get_height() - 90 : 560;
        const auto v = geo::fit(m_located, w, h, 14);
        shumate_viewport_set_zoom_level(m_tiles->viewport(), v.zoom);
        shumate_map_center_on(shumate_simple_map_get_map(m_tiles->map), v.lat, v.lon);
        m_fitted = true;
    }
    m_pin_zoom = -1;
#endif
    rebuild_pins();
}

void MapPage::center_on(double lat, double lon) {
#ifdef PHOTOS_HAVE_SHUMATE
    shumate_viewport_set_zoom_level(m_tiles->viewport(), 15);
    shumate_map_center_on(shumate_simple_map_get_map(m_tiles->map), lat, lon);
    m_fitted = true;
#else
    (void)lat; (void)lon;
#endif
}

#ifdef PHOTOS_HAVE_SHUMATE
// The pins are regrouped when the WHOLE zoom changes (not on every step of a
// smooth zoom), once per idle.
void MapPage::zoom_changed() {
    if (m_rebuild_queued) return;
    m_rebuild_queued = true;
    Glib::signal_idle().connect_once([this] {
        m_rebuild_queued = false;
        rebuild_pins();
    });
}
#endif

void MapPage::rebuild_pins() {
#ifdef PHOTOS_HAVE_SHUMATE
    const double zoom = shumate_viewport_get_zoom_level(m_tiles->viewport());
    const int whole = int(std::floor(zoom));
    if (whole == m_pin_zoom) return;
    m_pin_zoom = whole;
    shumate_marker_layer_remove_all(m_tiles->layer);
    for (const auto& pin : geo::cluster(m_located, whole, 52)) {
        auto* marker = shumate_marker_new();
        shumate_location_set_location(SHUMATE_LOCATION(marker), pin.lat, pin.lon);
        shumate_marker_set_child(marker, make_pin(pin, 52)->gobj());
        shumate_marker_layer_add_marker(m_tiles->layer, marker);
    }
#else
    while (auto* c = m_cards.get_child_at_index(0)) m_cards.remove(*c);
    // Without the map: one card per place (city-sized pins, zoom 10).
    for (const auto& pin : geo::cluster(m_located, 10)) {
        auto card = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 6);
        card->add_css_class("card");
        card->add_css_class("place-card");
        card->append(*make_pin(pin, 160));
        auto title = Gtk::make_managed<Gtk::Label>(pin.place.empty() ? geo::coords(pin.lat, pin.lon) : pin.place);
        title->add_css_class("card-title");
        title->set_xalign(0.0f);
        title->set_ellipsize(Pango::EllipsizeMode::END);
        auto sub = Gtk::make_managed<Gtk::Label>(std::to_string(pin.ids.size()) +
                                                 (pin.ids.size() == 1 ? " photo  ·  " : " photos  ·  ") +
                                                 geo::coords(pin.lat, pin.lon));
        sub->add_css_class("card-sub");
        sub->set_xalign(0.0f);
        card->append(*title);
        card->append(*sub);
        m_cards.append(*card);
    }
#endif
}

}  // namespace photos
