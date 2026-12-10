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
    # The SHORTCUT-REGISTRY paradigm: one list, two consumers (App wires accels
    # from it, ShortcutsDialog renders from it) so a key and its advertised row
    # can't drift. GTK-free, so it lives in core and the selftest guards it
    # headless -- a pure test proves no two chords collide.
    src/model/Shortcuts.cpp
    # s001 -- the library: Photo / Folder, the PhotoSource seam, the fixtures.
    src/model/Library.cpp
    # s002 -- the metadata drawer: summary of the selection, the edit verbs
    # (through the journal), the edits file.
    src/model/Metadata.cpp
    # s005 -- the .xmp sidecars: read at scan time, written as edits happen.
    src/model/Xmp.cpp
    # s001 -- the look stone's GTK-free half: page states, tints, the sidebar as data.
    src/model/Look.cpp
    # s003 -- the real source: a folder walk, EXIF dates, file sizes.
    src/model/FolderSource.cpp
    # s007 -- the list of library folders (add / remove), scanned as one source.
    src/model/LibraryFolders.cpp
    src/model/Viewer.cpp
    src/model/Filter.cpp
    src/model/Trash.cpp
    src/model/Albums.cpp
    src/model/FileOps.cpp
    src/model/Search.cpp
    src/model/Geo.cpp
    src/model/Develop.cpp
    src/model/Compare.cpp
    src/model/Dupes.cpp
    src/model/Transfer.cpp
    src/model/About.cpp
    src/model/Colour.cpp
    src/model/Klimt.cpp
)
target_include_directories(photos_model PUBLIC include)
# Vendored nlohmann/json (header-only, MIT), PRIVATE -- an implementation detail
# of the pump, no consumer inherits the include (CANON: surprise-free build).
target_include_directories(photos_model PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# ── Headless selftest -- exercises the core with no display ────────────────────
# model/Stones -- Cairn's undo demo model -- is a TEST FIXTURE now (s010): the
# selftest drives the generic journal (model/Undo.hpp, which the photos'
# journal uses) through it. It is not in the app.
add_executable(photos_selftest src/model/selftest.cpp src/model/Stones.cpp)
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
    # s001: the look, the thumbnails, the library pages.
    src/Look.cpp
    src/Thumbnail.cpp
    # s003: real thumbnails, decoded on workers, cached (memory + freedesktop).
    src/ThumbCache.cpp
    src/LibraryPage.cpp
    src/MapPage.cpp
    src/Develop.cpp
    src/CompareView.cpp
    src/DupesPage.cpp
    src/TransferDialogs.cpp
    src/Viewer.cpp
    # s002: the info drawer (the selection's metadata, editable).
    src/InfoPanel.cpp
    src/AboutWindow.cpp
    src/ColourWindow.cpp
    src/ShortcutsDialog.cpp
    src/Registry.cpp
    src/Log.cpp
)
target_include_directories(photos PRIVATE include ${GTKMM_INCLUDE_DIRS})
target_link_libraries(photos     PRIVATE ${GTKMM_LIBRARIES} photos_model spdlog::spdlog)
target_link_directories(photos   PRIVATE ${GTKMM_LIBRARY_DIRS})
target_compile_options(photos    PRIVATE ${GTKMM_CFLAGS_OTHER})

# s021: the About window shows the version.
target_compile_definitions(photos PRIVATE PHOTOS_VERSION="${PROJECT_VERSION}")

# s015: the Map page draws OpenStreetMap tiles with libshumate when it is
# there (Fedora: libshumate-devel, Ubuntu: libshumate-dev). Without it Photos
# still builds and the Map page lists the places as cards instead.
pkg_check_modules(SHUMATE IMPORTED_TARGET shumate-1.0)
if(SHUMATE_FOUND)
    target_link_libraries(photos PRIVATE PkgConfig::SHUMATE)
    target_compile_definitions(photos PRIVATE PHOTOS_HAVE_SHUMATE=1 PHOTOS_SHUMATE_VERSION="${SHUMATE_VERSION}")
    message(STATUS "Map: libshumate ${SHUMATE_VERSION} -- tiles on")
else()
    message(STATUS "Map: libshumate not found -- the Map page lists places (dnf install libshumate-devel for the map)")
endif()

# ── s004: install rules -- `cmake --install build` puts Photos on the desktop ──
# The same set install.sh / install-desktop.sh lay into ~/.local, but standard
# (GNUInstallDirs, so --prefix and DESTDIR work for a package or /usr/local):
#   bin/photos
#   share/applications/io.github.scott8420.Photos.desktop      (Exec= the installed binary)
#   share/dbus-1/services/io.github.scott8420.Photos.service   (DBusActivatable needs it)
#   share/icons/hicolor/scalable/apps/io.github.scott8420.Photos.svg           the glassy icon
#   share/icons/hicolor/symbolic/apps/io.github.scott8420.Photos-symbolic.svg  the one-colour logo
# The icons are ALSO compiled into the binary (gresource) for the in-app logo;
# the shell, the dock and the app grid can't see inside it, hence the files.
include(GNUInstallDirs)
set(PHOTOS_APP_ID "io.github.scott8420.Photos")
# Exec= is written at INSTALL time, not configure time, so
# `cmake --install build --prefix ~/.local` points it at the right binary.
install(CODE "
  set(EXEC \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/photos\")
  configure_file(\"${CMAKE_CURRENT_SOURCE_DIR}/data/${PHOTOS_APP_ID}.desktop.in\"
                 \"${CMAKE_CURRENT_BINARY_DIR}/${PHOTOS_APP_ID}.desktop\" @ONLY)
  configure_file(\"${CMAKE_CURRENT_SOURCE_DIR}/data/${PHOTOS_APP_ID}.service.in\"
                 \"${CMAKE_CURRENT_BINARY_DIR}/${PHOTOS_APP_ID}.service\" @ONLY)
")
install(TARGETS photos RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${PHOTOS_APP_ID}.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${PHOTOS_APP_ID}.service
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES data/${PHOTOS_APP_ID}.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES resources/icons/scalable/apps/photos-logo-symbolic.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/symbolic/apps
        RENAME ${PHOTOS_APP_ID}-symbolic.svg)
# Refresh the icon cache and desktop database -- only on a live install, not
# when packaging into a DESTDIR (the package's own triggers do it there).
install(CODE "
  if(NOT DEFINED ENV{DESTDIR} OR \"\$ENV{DESTDIR}\" STREQUAL \"\")
    find_program(_gtk4_icon_cache gtk4-update-icon-cache)
    find_program(_gtk_icon_cache  gtk-update-icon-cache)
    find_program(_desktop_db      update-desktop-database)
    set(_share \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}\")
    set(_hicolor \"\${_share}/icons/hicolor\")
    if(_gtk4_icon_cache)
      execute_process(COMMAND \${_gtk4_icon_cache} -qtf \${_hicolor})
    elseif(_gtk_icon_cache)
      execute_process(COMMAND \${_gtk_icon_cache} -qtf \${_hicolor})
    endif()
    if(_desktop_db)
      execute_process(COMMAND \${_desktop_db} -q \"\${_share}/applications\")
    endif()
  endif()
")
