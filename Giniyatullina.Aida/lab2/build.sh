#!/usr/bin/env bash
#
# Builds every host_<type>/client_<type> pair from src/conn_<type>.cpp.
# Intermediate CMake files live in a temporary directory removed on exit.

set -euo pipefail

readonly PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/lab2-build.XXXXXXXX")"
cleanup() {
    rm -rf -- "${BUILD_DIR}"
}
trap cleanup EXIT

cmake -S "${PROJECT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="${BUILD_DIR}/bin"
cmake --build "${BUILD_DIR}" --parallel "$(nproc 2>/dev/null || echo 2)"

shopt -s nullglob
binaries=("${BUILD_DIR}"/bin/host_* "${BUILD_DIR}"/bin/client_*)
if [ ${#binaries[@]} -eq 0 ]; then
    echo "build.sh: no executables were produced" >&2
    exit 1
fi
for binary in "${binaries[@]}"; do
    install -m 755 "${binary}" "${PROJECT_DIR}/"
    echo "built $(basename "${binary}")"
done