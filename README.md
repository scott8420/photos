# Photos

A photo manager for the GNOME desktop: your folders and their thumbnails,
front and centre, in a colourful dark skin (Rouster's look).

Seeded from **Cairn** (gtkmm-4, C++23): named widgets + a live registry,
per-area logging, the split Shell, undo through one door, and the look. Cairn's
demo pages (Document, Recent menu, Registry, Undo, Tile), its edge drawers and
the quick-settings tile were taken out in s010.

## Status (s010)

- **All photos**: a thumbnail grid of the photos in your library folders,
  newest first; ratings, flags and a filter bar; the info drawer (Ctrl+I) to
  read and edit their metadata (kept in .xmp sidecars); a full-size viewer
  and slideshow.
- **Folders**: every folder as a card with a cover mosaic. The library
  folders are chips at the top (Add folder, an x to remove); a card's x or
  right-click hides a folder.
- `PHOTOS_FIXTURES=1 ./build/photos` shows 32 made-up photos instead.

## Build & run

```
./build.sh
./build/photos_selftest     # the GTK-free model, headless
./build/photos              # opens on All photos
PHOTOS_LOOK=0 ./build/photos   # the plain shell (stock sidebar, follows light/dark)

./install.sh                # app + desktop entry + icon + D-Bus service, under ~/.local
./uninstall.sh
```

Deps (Fedora): `gtkmm4.0-devel spdlog-devel cmake gcc-c++` (and `librsvg2`
for the SVG icons, installed with GNOME).
Deps (Ubuntu/Debian): `libgtkmm-4.0-dev libspdlog-dev cmake g++ librsvg2-common`.

## Layout

| Where | What |
|---|---|
| `include/model/`, `src/model/` | GTK-free, exercised by `photos_selftest`. `Library` (photos, folders, the `PhotoSource` seam, fixtures), `Look` (the sidebar as data, tints), `FolderSource` / `LibraryFolders` (the scan), `Metadata`, `Xmp`, `Viewer`, `Filter`. `Stones` is a selftest fixture for the journal |
| `LibraryPage.*` | All photos + Folders |
| `Thumbnail.*` | the thumbnail and the folder cover |
| `Look.*`, `resources/look.css` | the skin (on by default) |
| `Shell.hpp` + `Shell_{zones,bindings,handlers,helpers}.cpp` | the window; the header is the index |
| `data/`, `install*.sh` | desktop entry, D-Bus service, the colour app icon |

The project docs (RULES, HANDOFF, ARC, ARCHITECTURE, CANON, PROGRESS) live
outside the repo, in the workspace's `docs/`.

App ID: `io.github.scott8420.Photos`.
