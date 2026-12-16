#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$ROOT/.build"
cleanup() { rm -rf "$BUILD_DIR"; }
trap cleanup EXIT
mkdir -p "$BUILD_DIR"
g++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -O2 -I"$ROOT/src" \
  "$ROOT/src/main.cpp" "$ROOT/src/reminder_daemon.cpp" \
  -o "$BUILD_DIR/reminderd"
install -m 0755 "$BUILD_DIR/reminderd" "$ROOT/reminderd"
echo "Build successful: $ROOT/reminderd"
