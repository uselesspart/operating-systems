#!/bin/sh
set -eu
cd "$(dirname "$0")"
sh build.sh

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cp bin/directory_history "$tmp/"
${CXX:-g++} -std=c++17 -Wall -Wextra -Werror test_daemon.cpp -o "$tmp/test_daemon"
cd "$tmp"
timeout 30 ./test_daemon
