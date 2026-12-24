#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p bin
${CXX:-g++} -std=c++17 -O2 -Wall -Wextra -Werror daemon.cpp -o bin/directory_history
