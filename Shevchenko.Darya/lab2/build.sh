#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

rm -rf build
mkdir -p build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"

# Удаляем промежуточные файлы CMake по требованию задания
rm -rf build

echo "Готово. Исполняемые файлы:"
ls -1 host_* 2>/dev/null || true
