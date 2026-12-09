#!/usr/bin/env bash
# Photos build. Deps (Ubuntu/Debian): libgtkmm-4.0-dev libspdlog-dev cmake g++.
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
cmake -B build
cmake --build build -- -j"$(nproc)"
echo ""
echo "Built: ./build/photos  and  ./build/photos_selftest"
echo "Smoke: ./build/photos_selftest"
