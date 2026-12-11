#!/bin/bash

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

wait_for_text() {
    local file=$1
    local text=$2
    local tries=${3:-100}
    local i
    for i in $(seq 1 "$tries"); do
        if [ -f "$file" ] && grep -qF "$text" "$file"; then
            return 0
        fi
        sleep 0.1
    done
    return 1
}

stop_host() {
    local pid=$1
    if [ -z "$pid" ]; then
        return 0
    fi
    kill -TERM "$pid" 2>/dev/null || true
    local i
    for i in $(seq 1 50); do
        if ! kill -0 "$pid" 2>/dev/null; then
            break
        fi
        sleep 0.1
    done
    kill -KILL "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
}

process_alive() {
    local pid=$1
    local stat
    stat=$(cat "/proc/$pid/stat" 2>/dev/null) || return 1
    stat=${stat##*) }
    case "$stat" in
        Z*) return 1 ;;
        *) return 0 ;;
    esac
}

host_code() {
    local name
    name=$(basename "$1")
    echo "${name#host_}"
}

cleanup_paths() {
    local code=$1
    local pid=$2
    rm -f "/tmp/chat_${code}_${pid}_c2s" "/tmp/chat_${code}_${pid}_s2c" \
          "/tmp/chat_${code}_${pid}.sock"
    rm -f "/dev/shm/sem.chat_${code}_${pid}_sem"
    rm -f "/dev/shm/mqueue/chat_${code}_${pid}" 2>/dev/null || true
}
