#!/usr/bin/env bash
set -u
set -o pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")" || exit 1
command -v g++ >/dev/null 2>&1 || { printf 'Нужен g++\n' >&2; exit 1; }
output=$(mktemp ./lab3.build.XXXXXX) || exit 1
trap 'rm -f -- "$output"' EXIT
trap 'exit 1' HUP INT TERM
g++ -std=c++17 -Wall -Wextra -Werror -O2 -pthread ./*.cpp -o "$output" || exit 1
chmod 755 -- "$output" || exit 1
mv -f -- "$output" ./lab3 || exit 1
