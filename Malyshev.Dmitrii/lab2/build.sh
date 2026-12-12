#!/usr/bin/env bash
# Сборка всех исполняемых файлов host_* через CMake.
# Промежуточные файлы CMake (каталог build) удаляются после сборки.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

cleanup() { rm -rf build; }
trap cleanup EXIT

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"

echo "Build OK:"
ls host_* client_* 2>/dev/null || true
