#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
"$ROOT/build.sh"
"$ROOT/reminderd" --help | grep -q "Usage: reminderd"
echo "Build and help tests passed"
