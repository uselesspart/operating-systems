#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p bin
${CXX:-g++} -std=c++17 -O2 -Wall -Wextra -Werror -pthread main.cpp -o bin/stacks
