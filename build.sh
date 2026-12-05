#!/usr/bin/env sh
# Builds Sens Lab on Linux or macOS. Needs CMake, a C++17 compiler and git.
set -e
cd "$(dirname "$0")"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
echo "Built: build/senslab"
./build/senslab
