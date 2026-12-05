#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: $0 CONFIG DATE TIME [-h|-d|-w] MESSAGE" >&2
  echo "Example: $0 reminder.conf 2026-12-31 23:00 -d \"Check the report\"" >&2
  exit 2
}

[[ $# -ge 4 ]] || usage
config=$1
date=$2
time=$3
shift 3
flag=""
if [[ ${1:-} == "-h" || ${1:-} == "-d" || ${1:-} == "-w" ]]; then
  flag=$1
  shift
fi
[[ $# -gt 0 ]] || usage
message="$*"

[[ $date =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]] || usage
[[ $time =~ ^([01][0-9]|2[0-3]):[0-5][0-9]$ ]] || usage
mkdir -p "$(dirname "$config")" 2>/dev/null || true
touch "$config"
printf '%s %s %s%s\n' "$date" "$time" "${flag:+$flag }" "$message" >> "$config"
echo "Reminder added to $config"
