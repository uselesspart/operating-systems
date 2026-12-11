#!/bin/bash
set -u

HOST_BIN=${1:-}
CLIENT_BIN=${2:-}
if [ -z "$HOST_BIN" ] || [ -z "$CLIENT_BIN" ]; then
    echo "Использование: $0 host client" >&2
    exit 2
fi

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
. "$SCRIPT_DIR/common.sh"

TMP=$(mktemp -d)
CODE=$(host_code "$HOST_BIN")
HOST_PID=""
CLIENT_PID=""

cleanup() {
    if [ -n "$CLIENT_PID" ]; then
        kill -KILL "$CLIENT_PID" 2>/dev/null || true
        wait "$CLIENT_PID" 2>/dev/null || true
    fi
    if [ -n "$HOST_PID" ]; then
        stop_host "$HOST_PID"
        cleanup_paths "$CODE" "$HOST_PID"
    fi
    rm -rf "$TMP"
}
trap cleanup EXIT

export QT_QPA_PLATFORM=offscreen
export CHAT_IDLE_TIMEOUT=2

"$HOST_BIN" >"$TMP/host.log" 2>&1 &
HOST_PID=$!
wait_for_text "$TMP/host.log" "ожидание клиента" 100 || fail "хост не начал ожидание"

mkfifo "$TMP/input"
"$CLIENT_BIN" "$HOST_PID" <"$TMP/input" >"$TMP/client.log" 2>&1 &
CLIENT_PID=$!
exec 3>"$TMP/input"

wait_for_text "$TMP/host.log" "клиент присоединился" 50 || fail "клиент не подключился"
sleep 4

if process_alive "$CLIENT_PID"; then
    fail "хост не завершил неактивного клиента"
fi
wait "$CLIENT_PID" 2>/dev/null || true
CLIENT_PID=""
exec 3>&-

wait_for_text "$TMP/host.log" "неактивен" 50 || fail "нет сообщения о неактивном клиенте"

stop_host "$HOST_PID"
cleanup_paths "$CODE" "$HOST_PID"
HOST_PID=""

echo "OK"
