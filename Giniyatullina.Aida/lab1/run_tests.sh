#!/usr/bin/env bash
#
# Builds the daemon, runs the C++ unit tests and the Python component tests.

set -euo pipefail

readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
readonly CXX="${CXX:-g++}"
readonly CXXFLAGS=(-std=c++17 -Wall -Werror -O2)
readonly UNIT_SOURCES=(
    "${SCRIPT_DIR}/src/common/common.cpp"
    "${SCRIPT_DIR}/src/common/logger.cpp"
    "${SCRIPT_DIR}/src/config/config.cpp"
    "${SCRIPT_DIR}/src/mover/mover.cpp"
    "${SCRIPT_DIR}/src/daemon/pid_file.cpp"
    "${SCRIPT_DIR}/src/daemon/schedule.cpp"
)

TEST_DIR="$(mktemp -d "${TMPDIR:-/tmp}/lab1-tests.XXXXXX")"
cleanup() {
    rm -rf "${TEST_DIR}"
}
trap cleanup EXIT

if ! command -v python3 > /dev/null 2>&1; then
    echo "run_tests.sh: python3 not found" >&2
    exit 1
fi

echo "== building the daemon =="
"${SCRIPT_DIR}/build.sh"

echo
echo "== building the unit tests =="
"${CXX}" "${CXXFLAGS[@]}" \
    -I"${SCRIPT_DIR}/src" -I"${SCRIPT_DIR}/tests/support" \
    "${UNIT_SOURCES[@]}" "${SCRIPT_DIR}"/tests/unit/*.cpp \
    -o "${TEST_DIR}/unit_tests"

echo
echo "== unit tests =="
"${TEST_DIR}/unit_tests"

echo
echo "== component tests =="
cd "${SCRIPT_DIR}"
PYTHONDONTWRITEBYTECODE=1 \
LAB1_DAEMON="${SCRIPT_DIR}/lab1daemon" \
    python3 -m unittest discover -s tests/component -p 'test_*.py' -v