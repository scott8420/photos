#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Photos for this user: the app, its desktop entry and
# D-Bus service, and the quick-settings tile. No root; all under ~/.local.
# (Fowler's shape.)
#
#   ~/.local/lib/photos/photos   the binary
#   ~/.local/bin/photos         a link to it, for the command line
#   ~/.local/share/...         desktop entry, D-Bus service, icons (install-desktop.sh)
#   ~/.local/share/gnome-shell/extensions/photos-tile@...   the tile (install-extension.sh)
#
# Builds first (./build.sh is incremental). Re-run after pulling changes.
# Safe while Photos runs: the binary is replaced, not overwritten; quit and
# reopen Photos to use the new one. A new tile needs a log out / in.
#
# ./install.sh --uninstall  takes all of it out. Recents stay
# (~/.local/share/photos).
# ─────────────────────────────────────────────────────────────────────────────
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"

LIB="$HOME/.local/lib/photos"
BIN="$HOME/.local/bin"

if [ "${1:-}" = "--uninstall" ]; then
    ./install-extension.sh --uninstall
    ./install-desktop.sh --uninstall
    rm -f "$BIN/photos"
    rm -rf "$LIB"
    echo ""
    echo "Photos uninstalled. Kept: ~/.local/share/photos (recents)."
    exit 0
fi

./build.sh
[ -f build/photos ] || { echo "Missing build/photos after the build." >&2; exit 1; }

mkdir -p "$LIB" "$BIN"
# Copy beside, then rename: a running Photos keeps its old file, nothing is
# half-written ("Text file busy" never happens).
install -m 755 build/photos "$LIB/.photos.new" && mv -f "$LIB/.photos.new" "$LIB/photos"
ln -sfn "$LIB/photos" "$BIN/photos"
echo "Installed: $LIB/photos, linked from $BIN/photos"
case ":$PATH:" in *":$BIN:"*) ;; *) echo "Note: $BIN is not on your PATH -- the tile and app grid don't need it." ;; esac
echo ""

APP_EXEC="$LIB/photos" ./install-desktop.sh
echo ""
./install-extension.sh
