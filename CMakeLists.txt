cmake_minimum_required(VERSION 3.20)
project(photos VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED gtkmm-4.0)
find_package(spdlog REQUIRED)

# ── photos_model -- the GTK-free core (the model side of the one real seam) ──────
# No gtkmm on this library's link line, BY DESIGN: a stray UI include under
# model/ fails to compile, so the seam is enforced by the build graph and the
# core stays headless-testable. (docs/two-layer-seam.md.)
add_library(photos_model STATIC
    src/model/Recents.cpp
    src/model/TextMap.cpp
    # The SHORTCUT-REGISTRY paradigm: one list, two consumers (App wires accels
    # from it, ShortcutsDialog renders from it) so a key and its advertised row
    # can't drift. GTK-free, so it lives in core and the selftest guards it
    # headless -- a pure test proves no two chords collide.
    src/model/Shortcuts.cpp
    # The UNDO paradigm (s046): model/Undo.hpp is the journal (header-only, a
    # template over the app's store); Stones is the demo model + its verbs +
    # the verb table the selftest gate walks. docs/undo.md.
    src/model/Stones.cpp
    # The QUICK-SETTINGS-TILE stone: the app side of what the tile sends --
    # cleaned and capped on arrival, the C++ twin of the tile's lib.js.
    # docs/quick-settings-tile.md.
    src/model/TileText.cpp
    # The DOCUMENT-LIFECYCLE stone (s002): open / untitled / dirty, the title,
    # which commands need a document, the demo's text read + write.
    # docs/document-lifecycle.md.
    src/model/Document.cpp
    # s001 -- the library: Photo / Folder, the PhotoSource seam, the fixtures.
    src/model/Library.cpp
    # s001 -- the look stone's GTK-free half: page states, tints, the sidebar as data.
    src/model/Look.cpp
)
target_include_directories(photos_model PUBLIC include)
# Vendored nlohmann/json (header-only, MIT), PRIVATE -- an implementation detail
# of the pump, no consumer inherits the include (CANON: surprise-free build).
target_include_directories(photos_model PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# ── Headless selftest -- exercises the core with no display ────────────────────
add_executable(photos_selftest src/model/selftest.cpp)
# The selftest reads look.css to hold the tints to the stylesheet.
target_compile_definitions(photos_selftest PRIVATE PHOTOS_LOOK_CSS="${CMAKE_CURRENT_SOURCE_DIR}/resources/look.css")
target_link_libraries(photos_selftest PRIVATE photos_model)

# ── App resources (gresource) -- the RESOURCE-PIPELINE paradigm ────────────────
# glib-compile-resources embeds resources/photos.gresource.xml into a C source;
# App::on_activate registers it and points the icon theme at the bundle so
# set_icon_name("photos-logo-symbolic") resolves out of the binary. The generated
# .c compiles as C (project enables C above) so photos_resources_get_resource()
# has C linkage, matching the extern "C" prototype in App.cpp. Adding an icon:
# drop the .svg in resources/icons/scalable/apps/, list it in the .xml, rebuild.
# (docs/resources-and-dialog-lifetime.md)
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
set(PHOTOS_GRESOURCE_XML "${CMAKE_CURRENT_SOURCE_DIR}/resources/photos.gresource.xml")
set(PHOTOS_RESOURCES_C   "${CMAKE_CURRENT_BINARY_DIR}/photos-resources.c")
file(GLOB PHOTOS_RESOURCE_FILES
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/scalable/apps/*.svg"
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/look.css"
     "${CMAKE_CURRENT_SOURCE_DIR}/data/*.svg")
add_custom_command(
    OUTPUT  "${PHOTOS_RESOURCES_C}"
    COMMAND "${GLIB_COMPILE_RESOURCES}"
            --target "${PHOTOS_RESOURCES_C}"
            --generate-source
            --c-name photos_resources
            photos.gresource.xml
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS "${PHOTOS_GRESOURCE_XML}" ${PHOTOS_RESOURCE_FILES}
    COMMENT "Compiling gresource bundle (photos-resources.c)"
    VERBATIM)

# ── photos -- the GTK app ───────────────────────────────────────────────────────
# The Shell is a SPLIT CLASS across TUs by category (see the index in
# include/Shell.hpp); all parts compile into the one photos::Shell.
add_executable(photos
    ${PHOTOS_RESOURCES_C}
    src/main.cpp
    src/App.cpp
    # Follows the desktop's light/dark preference (GTK4 will not do it for us
    # and we do not link libadwaita). Needs no new dependency: the D-Bus and
    # GSettings calls are GIO, which gtkmm-4.0 already brings in.
    src/Appearance.cpp
    src/Shell.cpp
    src/Shell_zones.cpp
    src/Shell_bindings.cpp
    src/Shell_handlers.cpp
    src/Shell_helpers.cpp
    # s002: what the document area shows while no document is open.
    src/WelcomePage.cpp
    # s001: the look, the thumbnails, the library pages.
    src/Look.cpp
    src/Thumbnail.cpp
    src/LibraryPage.cpp
    src/AboutWindow.cpp
    src/ShortcutsDialog.cpp
    src/Registry.cpp
    src/Log.cpp
)
target_include_directories(photos PRIVATE include ${GTKMM_INCLUDE_DIRS})
target_link_libraries(photos     PRIVATE ${GTKMM_LIBRARIES} photos_model spdlog::spdlog)
target_link_directories(photos   PRIVATE ${GTKMM_LIBRARY_DIRS})
target_compile_options(photos    PRIVATE ${GTKMM_CFLAGS_OTHER})
