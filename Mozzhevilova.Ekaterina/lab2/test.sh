#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
export QT_QPA_PLATFORM=offscreen XDG_RUNTIME_DIR="$tmp"
OUTPUT_DIR="$tmp" sh build.sh -DCHAT_TEST=ON
for chat in "$tmp"/host_*; do
    echo "$(basename "$chat"): обмен сообщениями, отключение, тайм-аут"
    SCENARIO=messages timeout 10 "$chat" > "$tmp/messages"
    grep -qx 'host OK' "$tmp/messages"
    grep -qx 'client OK' "$tmp/messages"
    SCENARIO=close timeout 10 "$chat"
    SCENARIO=timeout timeout 10 "$chat"
done
echo "Минута без сообщений клиента"
SCENARIO=idle timeout 70 "$tmp/host_sock"
