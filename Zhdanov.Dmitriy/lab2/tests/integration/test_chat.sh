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

cleanup() {
    if [ -n "$HOST_PID" ]; then
        stop_host "$HOST_PID"
        cleanup_paths "$CODE" "$HOST_PID"
    fi
    rm -rf "$TMP"
}
trap cleanup EXIT

export QT_QPA_PLATFORM=offscreen
export CHAT_IDLE_TIMEOUT=60

"$HOST_BIN" >"$TMP/host.log" 2>&1 &
HOST_PID=$!
wait_for_text "$TMP/host.log" "ожидание клиента" 100 || fail "хост не начал ожидание"

printf '/g привет\n/p секрет\n/q\n' | "$CLIENT_BIN" "$HOST_PID" >"$TMP/client.log" 2>&1
CLIENT_STATUS=$?
if [ "$CLIENT_STATUS" -ne 0 ]; then
    cat "$TMP/client.log" >&2
    fail "клиент завершился с кодом $CLIENT_STATUS"
fi

wait_for_text "$TMP/host.log" "привет" 50 || fail "хост не получил общее сообщение"
wait_for_text "$TMP/host.log" "секрет" 50 || fail "хост не получил личное сообщение"
wait_for_text "$TMP/host.log" "клиент завершил сеанс" 50 || fail "хост не увидел завершение клиента"

grep -qF "клиент присоединился" "$TMP/host.log" || fail "нет статуса подключения"
grep -qF "общее" "$TMP/host.log" || fail "нет пометки общего сообщения"
grep -qF "лично" "$TMP/host.log" || fail "нет пометки личного сообщения"

GENERAL_LINE=$(grep -nF "привет" "$TMP/host.log" | head -1 | cut -d: -f1)
PRIVATE_LINE=$(grep -nF "секрет" "$TMP/host.log" | head -1 | cut -d: -f1)
[ -n "$GENERAL_LINE" ] && [ -n "$PRIVATE_LINE" ] || fail "не удалось определить порядок сообщений"
[ "$GENERAL_LINE" -lt "$PRIVATE_LINE" ] || fail "нарушен порядок сообщений"

grep -qF "подключено к хосту" "$TMP/client.log" || fail "клиент не подтвердил подключение"

stop_host "$HOST_PID"
cleanup_paths "$CODE" "$HOST_PID"
HOST_PID=""

echo "OK"
