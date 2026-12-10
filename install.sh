#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Photos for this user: the app, its desktop entry and
# D-Bus service. No root; all under ~/.local.
# (Fowler's shape.)
#
#   ~/.local/lib/photos/photos   the binary
#   ~/.local/bin/photos         a link to it, for the command line
#   ~/.local/share/...         desktop entry, D-Bus service, icons (install-desktop.sh)
#
# Builds first (./build.sh is incremental). Re-run after pulling changes.
# Safe while Photos runs: the binary is replaced, not overwritten; quit and
# reopen Photos to use the new one.
#
# ./install.sh --uninstall  takes all of it out. Your edits and library
# folders stay (~/.local/share/photos, ~/.config/photos).
#
# s010: the quick-settings tile is gone (it fed the Tile demo page). Both
# paths take out a tile an older install left behind.
# ─────────────────────────────────────────────────────────────────────────────
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"

LIB="$HOME/.local/lib/photos"
BIN="$HOME/.local/bin"

remove_old_tile() {
    local uuid="photos-tile@scott8420.github.io"
    local dest="${XDG_DATA_HOME:-$HOME/.local/share}/gnome-shell/extensions/$uuid"
    [ -d "$dest" ] || return 0
    command -v gnome-extensions >/dev/null && gnome-extensions disable "$uuid" 2>/dev/null || true
    rm -rf "$dest"
    echo "Removed the old Photos tile (log out and in to clear it from the shell)."
}

if [ "${1:-}" = "--uninstall" ]; then
    remove_old_tile
    ./install-desktop.sh --uninstall
    rm -f "$BIN/photos"
    rm -rf "$LIB"
    echo ""
    echo "Photos uninstalled. Kept: ~/.local/share/photos and ~/.config/photos (your edits and folders)."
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
case ":$PATH:" in *":$BIN:"*) ;; *) echo "Note: $BIN is not on your PATH -- the app grid doesn't need it." ;; esac
echo ""

APP_EXEC="$LIB/photos" ./install-desktop.sh
remove_old_tile
