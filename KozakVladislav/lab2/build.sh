#!/usr/bin/env bash
set -euo pipefail

if (( $# > 1 )) || [[ ${1:-} != "" && ${1:-} != --test ]]; then
    printf 'Использование: %s [--test]\n' "$0" >&2
    exit 2
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
build_dir=$(mktemp -d)
trap 'rm -rf -- "$build_dir"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

tests=OFF
if [[ ${1:-} == --test ]]; then
    tests=ON
fi
cmake -S . -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING="$tests"
cmake --build "$build_dir" --parallel "${BUILD_JOBS:-2}"
if [[ $tests == ON ]]; then
    (cd -- "$build_dir" && ctest --parallel 6 --output-on-failure)
fi
for executable in "$build_dir"/host_*; do
    install -m 755 -- "$executable" "."
done
