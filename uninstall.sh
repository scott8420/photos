#!/usr/bin/env bash
# uninstall.sh -- take Photos out of ~/.local (the same as ./install.sh --uninstall).
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
exec ./install.sh --uninstall
