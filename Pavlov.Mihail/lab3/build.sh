#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
"${CXX:-g++}" -std=c++17 -O2 -Wall -Wextra -Werror -pthread src/*.cpp -o parallel_sets
