#!/bin/sh
set -eu
cd "$(dirname "$0")"
check=$(mktemp -d)
trap 'rm -rf "$check"' EXIT HUP INT TERM
${CXX:-g++} -std=c++17 -O2 -Wall -Wextra -Werror -pthread -DSTACK_TESTING -I. tests/reclamation.cpp -o "$check/reclamation"
timeout "${RECLAMATION_TIMEOUT:-60}" "$check/reclamation" >&2
timeout "${STACK_MATRIX_TIMEOUT:-120}" bin/stacks --matrix "${MAX_THREADS:-$(getconf _NPROCESSORS_ONLN)}" --items 30000 --repeats 3
