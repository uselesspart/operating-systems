#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cfg="$tmp/reminders.conf"

"$ROOT/scripts/add_event.sh" "$cfg" 2026-12-31 23:59 "One time event"
"$ROOT/scripts/add_event.sh" "$cfg" 2026-12-31 10:00 -d "Daily event"
"$ROOT/scripts/add_event.sh" "$cfg" 2026-12-31 11:00 -w "Weekly event"
"$ROOT/scripts/add_event.sh" "$cfg" 2026-12-31 12:00 -h "Hourly event"

grep -q '^2026-12-31 23:59 One time event$' "$cfg"
grep -q '^2026-12-31 10:00 -d Daily event$' "$cfg"
grep -q '^2026-12-31 11:00 -w Weekly event$' "$cfg"
grep -q '^2026-12-31 12:00 -h Hourly event$' "$cfg"

if "$ROOT/scripts/add_event.sh" "$cfg" 2026-99-99 12:00 "Bad date" >/dev/null 2>&1; then
  echo "Invalid date was accepted" >&2
  exit 1
fi
if "$ROOT/scripts/add_event.sh" "$cfg" 2026-12-31 99:99 "Bad time" >/dev/null 2>&1; then
  echo "Invalid time was accepted" >&2
  exit 1
fi
echo "All add_event tests passed"
