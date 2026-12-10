#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build_dir="$project_dir/build"
# All files in build/ are generated; discard leftovers from older builds too.
rm -rf -- "$build_dir"
work_dir=$(mktemp -d "${TMPDIR:-/tmp}/polynet-build.XXXXXX")
cleanup() { rm -rf -- "$work_dir"; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

cmake -S "$project_dir" -B "$work_dir" "$@"
cmake --build "$work_dir" --parallel "${JOBS:-4}"
# Publish only runnable programs. Cache, objects, libraries and generated
# makefiles stay in work_dir and are removed by the EXIT trap, also on errors.
mkdir -p "$build_dir/bin"
cmake -E copy_directory "$work_dir/bin" "$build_dir/bin"
