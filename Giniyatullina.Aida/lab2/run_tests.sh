#!/usr/bin/env bash

set -euo pipefail

readonly PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/lab2-tests.XXXXXXXX")"
cleanup() {
    rm -rf -- "${BUILD_DIR}"
}
trap cleanup EXIT

"${PROJECT_DIR}/build.sh"

cmake -S "${PROJECT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Debug \
    -DBUILD_TESTS=ON \
    -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="${BUILD_DIR}/bin"
cmake --build "${BUILD_DIR}" --parallel "$(nproc 2>/dev/null || echo 2)"

echo
echo "== unit tests =="
"${BUILD_DIR}/bin/unit_tests"

echo
echo "== integration tests =="
cd "${PROJECT_DIR}"
QT_QPA_PLATFORM=offscreen PYTHONDONTWRITEBYTECODE=1 \
    python3 tests/integration/test_lab2.py