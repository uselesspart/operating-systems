#!/bin/bash
set -u

HOST_MQ=${1:-}
CLIENT_MQ=${2:-}
HOST_FIFO=${3:-}
CLIENT_FIFO=${4:-}
if [ -z "$HOST_MQ" ] || [ -z "$CLIENT_MQ" ] || [ -z "$HOST_FIFO" ] || [ -z "$CLIENT_FIFO" ]; then
    echo "Использование: $0 host_mq client_mq host_fifo client_fifo" >&2
    exit 2
fi

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
. "$SCRIPT_DIR/common.sh"

TMP=$(mktemp -d)
HOST_PID=""
CODE=""

cleanup() {
    if [ -n "$HOST_PID" ]; then
        stop_host "$HOST_PID"
        if [ -n "$CODE" ]; then
            cleanup_paths "$CODE" "$HOST_PID"
        fi
    fi
    rm -rf "$TMP"
}
trap cleanup EXIT

export QT_QPA_PLATFORM=offscreen

CODE=mq
"$HOST_MQ" >"$TMP/mq.log" 2>&1 &
HOST_PID=$!
wait_for_text "$TMP/mq.log" "ожидание клиента" 100 || fail "хост mq не начал ожидание"
wait_for_text "$TMP/mq.log" "клиент не подключился за 5 секунд" 100 || fail "нет тайм-аута ожидания клиента"
stop_host "$HOST_PID"
cleanup_paths "$CODE" "$HOST_PID"
HOST_PID=""

CODE=fifo
"$HOST_FIFO" >"$TMP/fifo.log" 2>&1 &
HOST_PID=$!
wait_for_text "$TMP/fifo.log" "ожидание клиента" 100 || fail "хост fifo не начал ожидание"
kill -STOP "$HOST_PID" 2>/dev/null || fail "не удалось остановить хост fifo"

START=$(date +%s)
"$CLIENT_FIFO" "$HOST_PID" >"$TMP/client.log" 2>&1
STATUS=$?
END=$(date +%s)
kill -CONT "$HOST_PID" 2>/dev/null || true

[ "$STATUS" -ne 0 ] || fail "клиент не завершился по тайм-ауту"
ELAPSED=$((END - START))
[ "$ELAPSED" -ge 4 ] || fail "клиент завершился без ожидания ($ELAPSED с)"

stop_host "$HOST_PID"
cleanup_paths "$CODE" "$HOST_PID"
HOST_PID=""

echo "OK"
