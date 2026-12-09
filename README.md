# Photos

A photo manager for the GNOME desktop: your folders and their thumbnails,
front and centre, in a colourful dark skin (Rouster's look).

Seeded from **Cairn** (gtkmm-4, C++23), so it starts with Cairn's paradigms
already in place: named widgets + a live registry, per-area logging, the split
Shell, undo through one door, edge drawers, the document lifecycle, the
quick-settings tile, and the look.

## Status (s001)

- **All photos**: a thumbnail grid, newest first, with a size slider. Click a
  photo to see its name, date and size under the title.
- **Folders**: every folder as a card with a cover mosaic of its newest
  photos. Click one to see just that folder; the chip's x shows them all again.
- The photos are **fixtures** (32 made-up photos in 5 folders, painted as
  gradients). They come in through `model::PhotoSource`, the same interface
  the real folder scan will implement, so the pages should not change when
  it lands.
- The sidebar's **From Cairn** pages are the seed's working examples. Each
  goes when the Photos page that replaces it lands.

## Build & run

```
./build.sh
./build/photos_selftest     # the GTK-free model, headless
./build/photos              # opens on All photos
PHOTOS_LOOK=0 ./build/photos   # the plain shell (stock sidebar, follows light/dark)

./install.sh                # app + desktop entry + icon + D-Bus service + tile, under ~/.local
./uninstall.sh
```

Deps (Fedora): `gtkmm4.0-devel spdlog-devel cmake gcc-c++` (and `librsvg2`
for the SVG icons, installed with GNOME).
Deps (Ubuntu/Debian): `libgtkmm-4.0-dev libspdlog-dev cmake g++ librsvg2-common`.

## Layout

| Where | What |
|---|---|
| `include/model/`, `src/model/` | GTK-free, exercised by `photos_selftest`. `Library` (photos, folders, the `PhotoSource` seam, fixtures), `Look` (the sidebar as data, tints), and the seed's stones |
| `LibraryPage.*` | All photos + Folders |
| `Thumbnail.*` | the thumbnail and the folder cover |
| `Look.*`, `resources/look.css` | the skin (on by default) |
| `Shell.hpp` + `Shell_{zones,bindings,handlers,helpers}.cpp` | the window; the header is the index |
| `data/`, `install*.sh` | desktop entry, D-Bus service, the colour app icon |

The project docs (RULES, HANDOFF, ARC, ARCHITECTURE, CANON, PROGRESS) live
outside the repo, in the workspace's `docs/`.

App ID: `io.github.scott8420.Photos`.
