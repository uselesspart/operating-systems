#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
"$ROOT/build.sh"
ctest --test-dir "$ROOT/.build" --output-on-failure
for target in host_pipe host_fifo host_sock client_pipe client_fifo client_sock; do
  test -x "$ROOT/.build/$target"
done
echo "Build and tests passed."
