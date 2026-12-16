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
date -d "$date $time" >/dev/null 2>&1 || usage
mkdir -p "$(dirname "$config")" 2>/dev/null || true
touch "$config"
# Serialize appends with the daemon's config persistence operation.
exec 9>>"$config"
flock -x 9
printf '%s %s %s%s\n' "$date" "$time" "${flag:+$flag }" "$message" >&9
pid_file="/tmp/reminderd-$(id -u).pid"
if [[ -r "$pid_file" ]]; then
  read -r daemon_pid < "$pid_file" || true
  if [[ ${daemon_pid:-} =~ ^[1-9][0-9]*$ ]] && kill -0 "$daemon_pid" 2>/dev/null; then
    kill -HUP "$daemon_pid"
  fi
fi
echo "Reminder added to $config"
