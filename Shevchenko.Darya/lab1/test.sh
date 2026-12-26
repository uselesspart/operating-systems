#!/usr/bin/env bash
###############################################################################
# test.sh — Скрипт тестирования проекта file_sorter (Лабораторная работа №1)
###############################################################################

set -euo pipefail

# ============================================================================
# Константы
# ============================================================================
readonly PROJECT_NAME="file_sorter"
readonly TEST_DIR="/tmp/lab1_tests_$$"
readonly TEST_CONFIG="${TEST_DIR}/test_daemon.conf"
readonly TEST_SRC_DIR="${TEST_DIR}/source"
readonly TEST_DST_DIR="${TEST_DIR}/destination"
readonly PID_FILE="${TEST_DIR}/sorter.pid"
readonly TEST_INTERVAL=3

# Цвета
readonly COLOR_RESET='\033[0m'
readonly COLOR_GREEN='\033[0;32m'
readonly COLOR_RED='\033[0;31m'
readonly COLOR_BLUE='\033[0;34m'
readonly COLOR_YELLOW='\033[1;33m'

# Счётчики
TESTS_PASSED=0
TESTS_FAILED=0
TESTS_TOTAL=0

# ============================================================================
# Логирование
# ============================================================================
log_info()    { echo -e "${COLOR_BLUE}[INFO]${COLOR_RESET} $1"; }
log_success() { echo -e "${COLOR_GREEN}[PASS]${COLOR_RESET} $1"; TESTS_PASSED=$((TESTS_PASSED + 1)); TESTS_TOTAL=$((TESTS_TOTAL + 1)); }
log_error()   { echo -e "${COLOR_RED}[FAIL]${COLOR_RESET} $1"; TESTS_FAILED=$((TESTS_FAILED + 1)); TESTS_TOTAL=$((TESTS_TOTAL + 1)); }
log_warning() { echo -e "${COLOR_YELLOW}[WARN]${COLOR_RESET} $1"; }
log_test()    { echo -e "\n${COLOR_BLUE}=== ТЕСТ: $1 ===${COLOR_RESET}"; }

# ============================================================================
# Справка
# ============================================================================
show_help() {
    cat << EOF
Использование: $0 [ОПЦИИ]

Тестирование проекта ${PROJECT_NAME}.

Опции:
  -h, --help       Показать эту справку
  -q, --quiet      Минимальный вывод
  -s, --skip-build Пропустить этап сборки
EOF
}

# ============================================================================
# Очистка
# ============================================================================
cleanup() {
    log_info "Очистка тестовых данных..."

    if [[ -f "${PID_FILE}" ]]; then
        local pid
        pid=$(cat "${PID_FILE}" 2>/dev/null || echo "")
        if [[ -n "${pid}" ]] && kill -0 "${pid}" 2>/dev/null; then
            kill -TERM "${pid}" 2>/dev/null || true
            sleep 1
            kill -9 "${pid}" 2>/dev/null || true
        fi
        rm -f "${PID_FILE}"
    fi

    rm -rf "${TEST_DIR}"
    log_info "Очистка завершена."
}

trap cleanup EXIT

# ============================================================================
# Настройка окружения
# ============================================================================
setup_test_environment() {
    log_info "Настройка тестового окружения..."

    mkdir -p "${TEST_SRC_DIR}" "${TEST_DST_DIR}"

    echo "new file content" > "${TEST_SRC_DIR}/new_file.txt"
    echo "another new file" > "${TEST_SRC_DIR}/another_file.dat"

    echo "old file content" > "${TEST_SRC_DIR}/old_file.txt"
    touch -t 202001010000 "${TEST_SRC_DIR}/old_file.txt"

    cat > "${TEST_CONFIG}" << EOF
# Тестовая конфигурация
interval=${TEST_INTERVAL}
src_dir=${TEST_SRC_DIR}
dst_dir=${TEST_DST_DIR}
EOF

    log_success "Тестовое окружение настроено."
}

# ============================================================================
# Тест 1: Проверка сборки
# ============================================================================
test_build() {
    log_test "Проверка сборки"

    if [[ -f "${PROJECT_NAME}" ]]; then
        log_success "Исполняемый файл '${PROJECT_NAME}' существует."
    else
        log_error "Исполняемый файл '${PROJECT_NAME}' не найден. Запустите build.sh."
        exit 1
    fi

    if [[ -x "${PROJECT_NAME}" ]]; then
        log_success "Файл '${PROJECT_NAME}' имеет права на выполнение."
    else
        log_error "Файл '${PROJECT_NAME}' не является исполняемым."
        exit 1
    fi
}

# ============================================================================
# Тест 2: Запуск демона
# ============================================================================
test_daemon_start() {
    log_test "Запуск демона"

    # Демон демонизируется сам и родитель завершается.
    # Запускаем синхронно и проверяем код возврата.
    if ! ./"${PROJECT_NAME}" "${TEST_CONFIG}"; then
        log_error "Демон завершился с ошибкой при запуске."
        exit 1
    fi

    sleep 2

    # PID-файл должен быть в директории конфига
    if [[ ! -f "${PID_FILE}" ]]; then
        log_error "PID-файл не создан: ${PID_FILE}"
        exit 1
    fi

    local daemon_pid
    daemon_pid=$(cat "${PID_FILE}" 2>/dev/null || echo "")
    if [[ -z "${daemon_pid}" ]]; then
        log_error "PID-файл пуст."
        exit 1
    fi

    if kill -0 "${daemon_pid}" 2>/dev/null; then
        log_success "Демон запущен (PID: ${daemon_pid})."
    else
        log_error "Процесс с PID ${daemon_pid} не запущен."
        exit 1
    fi

    echo "${daemon_pid}" > "${TEST_DIR}/daemon.pid"
}

# ============================================================================
# Тест 3: Копирование файлов
# ============================================================================
test_file_copying() {
    log_test "Проверка копирования файлов"

    sleep $((TEST_INTERVAL + 2))

    if [[ -f "${TEST_DST_DIR}/NEW/new_file.txt" ]]; then
        log_success "Файл 'new_file.txt' скопирован в NEW."
    else
        log_error "Файл 'new_file.txt' не найден в NEW."
    fi

    if [[ -f "${TEST_DST_DIR}/NEW/another_file.dat" ]]; then
        log_success "Файл 'another_file.dat' скопирован в NEW."
    else
        log_error "Файл 'another_file.dat' не найден в NEW."
    fi

    if [[ -f "${TEST_DST_DIR}/OLD/old_file.txt" ]]; then
        log_success "Файл 'old_file.txt' скопирован в OLD."
    else
        log_error "Файл 'old_file.txt' не найден в OLD."
    fi
}

# ============================================================================
# Тест 4: SIGHUP
# ============================================================================
test_sighup_signal() {
    log_test "Проверка сигнала SIGHUP (перезагрузка конфигурации)"

    local daemon_pid
    daemon_pid=$(cat "${TEST_DIR}/daemon.pid")

    cat > "${TEST_CONFIG}" << EOF
# Изменённая конфигурация
interval=10
src_dir=${TEST_SRC_DIR}
dst_dir=${TEST_DST_DIR}
EOF

    if kill -HUP "${daemon_pid}" 2>/dev/null; then
        log_success "Сигнал SIGHUP отправлен успешно."
    else
        log_error "Не удалось отправить сигнал SIGHUP."
    fi

    sleep 2

    if kill -0 "${daemon_pid}" 2>/dev/null; then
        log_success "Демон продолжает работу после SIGHUP."
    else
        log_error "Демон завершился после SIGHUP."
    fi
}

# ============================================================================
# Тест 5: SIGTERM
# ============================================================================
test_sigterm_signal() {
    log_test "Проверка сигнала SIGTERM (корректное завершение)"

    local daemon_pid
    daemon_pid=$(cat "${TEST_DIR}/daemon.pid")

    if kill -TERM "${daemon_pid}" 2>/dev/null; then
        log_success "Сигнал SIGTERM отправлен успешно."
    else
        log_error "Не удалось отправить сигнал SIGTERM."
    fi

    sleep 2

    if ! kill -0 "${daemon_pid}" 2>/dev/null; then
        log_success "Демон корректно завершился."
    else
        log_error "Демон не завершился после SIGTERM."
        kill -9 "${daemon_pid}" 2>/dev/null || true
    fi

    if [[ ! -f "${PID_FILE}" ]]; then
        log_success "PID-файл удалён после завершения."
    else
        log_error "PID-файл не удалён после завершения."
        rm -f "${PID_FILE}"
    fi
}

# ============================================================================
# Итоги
# ============================================================================
print_results() {
    echo -e "\n${COLOR_BLUE}========================================${COLOR_RESET}"
    echo -e "${COLOR_BLUE}РЕЗУЛЬТАТЫ ТЕСТИРОВАНИЯ${COLOR_RESET}"
    echo -e "${COLOR_BLUE}========================================${COLOR_RESET}"
    echo -e "Всего тестов:    ${TESTS_TOTAL}"
    echo -e "Пройдено:        ${COLOR_GREEN}${TESTS_PASSED}${COLOR_RESET}"
    echo -e "Провалено:       ${COLOR_RED}${TESTS_FAILED}${COLOR_RESET}"
    echo -e "${COLOR_BLUE}========================================${COLOR_RESET}"

    if [[ ${TESTS_FAILED} -eq 0 ]]; then
        echo -e "${COLOR_GREEN}✓ Все тесты пройдены успешно!${COLOR_RESET}"
        exit 0
    else
        echo -e "${COLOR_RED}✗ Некоторые тесты провалены.${COLOR_RESET}"
        exit 1
    fi
}

# ============================================================================
# main
# ============================================================================
main() {
    # Переходим в директорию скрипта
    local script_dir
    script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
    cd "${script_dir}"

    local skip_build=false

    while [[ $# -gt 0 ]]; do
        case $1 in
            -h|--help)       show_help; exit 0 ;;
            -s|--skip-build) skip_build=true; shift ;;
            -q|--quiet)      shift ;;  # принимаем, но не используем
            *)               log_error "Неизвестная опция: $1"; show_help; exit 1 ;;
        esac
    done

    echo -e "${COLOR_BLUE}========================================${COLOR_RESET}"
    echo -e "${COLOR_BLUE}ТЕСТИРОВАНИЕ ПРОЕКТА ${PROJECT_NAME}${COLOR_RESET}"
    echo -e "${COLOR_BLUE}========================================${COLOR_RESET}\n"

    setup_test_environment

    if [[ "${skip_build}" != true ]]; then
        test_build
    fi

    test_daemon_start
    test_file_copying
    test_sighup_signal
    test_sigterm_signal

    print_results
}

main "$@"
