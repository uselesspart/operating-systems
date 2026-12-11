#!/bin/sh
set -eu

cd "$(dirname "$0")"

BUILD_DIR=$(mktemp -d)
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

if [ -n "${CMAKE_PREFIX_PATH:-}" ]; then
    cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$CMAKE_PREFIX_PATH"
else
    cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release
fi
cmake --build "$BUILD_DIR" -j

find . -maxdepth 1 -type f -name 'host_*' ! -name '*.cpp' ! -name '*.h' -delete
find . -maxdepth 1 -type f -name 'client_*' ! -name '*.cpp' ! -name '*.h' -delete
find "$BUILD_DIR" -maxdepth 1 -type f -name 'host_*' -exec cp {} . \;
find "$BUILD_DIR" -maxdepth 1 -type f -name 'client_*' -exec cp {} . \;
echo "Готово: $(pwd)"
