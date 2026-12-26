#!/usr/bin/env bash
###############################################################################
# uninstall.sh — Скрипт очистки проекта file_sorter
###############################################################################

set -euo pipefail

readonly PROJECT_NAME="file_sorter"
readonly PID_FILE="sorter.pid"

# Переходим в директорию скрипта
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${script_dir}"

echo "🧹 Очистка проекта '${PROJECT_NAME}'..."

# Останавливаем демон
if [[ -f "${PID_FILE}" ]]; then
    pid=$(cat "${PID_FILE}" 2>/dev/null || echo "")
    if [[ -n "${pid}" ]] && kill -0 "${pid}" 2>/dev/null; then
        echo "⚠️  Демон запущен (PID: ${pid}). Остановка..."
        kill -TERM "${pid}" 2>/dev/null || true
        sleep 1
        kill -9 "${pid}" 2>/dev/null || true
        echo "✓ Демон остановлен."
    fi
    rm -f "${PID_FILE}"
fi

# Удаляем исполняемый файл
if [[ -f "${PROJECT_NAME}" ]]; then
    rm -f "${PROJECT_NAME}"
    echo "✓ Удалён: ${PROJECT_NAME}"
fi

# Удаляем объектные и временные файлы
find . -name "*.o" -type f -delete 2>/dev/null || true
echo "✓ Удалены объектные файлы."

find . -name "*.tmp" -type f -delete 2>/dev/null || true
echo "✓ Удалены временные файлы."

echo "✅ Очистка завершена."
