#!/usr/bin/env bash
#
# Builds the lab1 daemon into a single executable file. Intermediate object
# files live in a temporary directory that is removed on exit, whatever the
# result of the build is.

set -euo pipefail

readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
readonly SOURCE_DIR="${SCRIPT_DIR}/src"
readonly TARGET="${SCRIPT_DIR}/lab1daemon"
readonly CXX="${CXX:-g++}"
readonly CXXFLAGS=(-std=c++17 -Wall -Werror -O2)

BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/lab1-build.XXXXXX")"
cleanup() {
    rm -rf "${BUILD_DIR}"
}
trap cleanup EXIT

if ! command -v "${CXX}" > /dev/null 2>&1; then
    echo "build.sh: compiler '${CXX}' not found" >&2
    exit 1
fi

if [ ! -d "${SOURCE_DIR}" ]; then
    echo "build.sh: source directory '${SOURCE_DIR}' not found" >&2
    exit 1
fi

mapfile -t sources < <(find "${SOURCE_DIR}" -name '*.cpp' -print | sort)
if [ ${#sources[@]} -eq 0 ]; then
    echo "build.sh: no source files in '${SOURCE_DIR}'" >&2
    exit 1
fi

objects=()
for source in "${sources[@]}"; do
    relative="${source#"${SOURCE_DIR}/"}"
    object="${BUILD_DIR}/${relative%.cpp}.o"
    mkdir -p "$(dirname "${object}")"
    echo "compiling ${relative}"
    "${CXX}" "${CXXFLAGS[@]}" -I"${SOURCE_DIR}" -c "${source}" -o "${object}"
    objects+=("${object}")
done

echo "linking $(basename "${TARGET}")"
"${CXX}" "${CXXFLAGS[@]}" -o "${TARGET}" "${objects[@]}"

echo "build.sh: done, executable is ${TARGET}"