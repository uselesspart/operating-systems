#!/usr/bin/env bash
###############################################################################
# build.sh — Скрипт сборки проекта file_sorter (Лабораторная работа №1)
###############################################################################

set -euo pipefail

# ============================================================================
# Константы
# ============================================================================
readonly PROJECT_NAME="file_sorter"
readonly COMPILER="${CXX:-g++}"
readonly CXX_STANDARD="17"
readonly CXX_FLAGS=(-std=c++${CXX_STANDARD} -Wall -Werror -O2)
readonly INCLUDE_DIR="include"
readonly SRC_DIR="src"
readonly OUTPUT_FILE="${PROJECT_NAME}"

# Цвета
readonly COLOR_RESET='\033[0m'
readonly COLOR_GREEN='\033[0;32m'
readonly COLOR_RED='\033[0;31m'
readonly COLOR_BLUE='\033[0;34m'
readonly COLOR_YELLOW='\033[1;33m'

# ============================================================================
# Логирование
# ============================================================================
log_info()    { echo -e "${COLOR_BLUE}[INFO]${COLOR_RESET} $1"; }
log_success() { echo -e "${COLOR_GREEN}[SUCCESS]${COLOR_RESET} $1"; }
log_error()   { echo -e "${COLOR_RED}[ERROR]${COLOR_RESET} $1" >&2; }
log_warning() { echo -e "${COLOR_YELLOW}[WARNING]${COLOR_RESET} $1"; }

# ============================================================================
# Справка
# ============================================================================
show_help() {
    cat << EOF
Использование: $0 [ОПЦИИ]

Сборка проекта ${PROJECT_NAME}.

Опции:
  -h, --help     Показать эту справку
  -c, --clean    Только очистить артефакты сборки
  -v, --verbose  Выводить подробную информацию о компиляции

Примеры:
  $0                 # Обычная сборка
  $0 --clean         # Очистка артефактов
  CXX=clang++ $0     # Сборка с clang++
EOF
}

# ============================================================================
# Проверка зависимостей
# ============================================================================
check_dependencies() {
    log_info "Проверка зависимостей..."

    if ! command -v "${COMPILER}" &> /dev/null; then
        log_error "Компилятор '${COMPILER}' не найден. Установите g++ 7+ или clang++ 5+."
        exit 1
    fi

    # Версия компилятора (портативно, без grep -P)
    local version
    version=$("${COMPILER}" --version | head -n1 | sed -n 's/.*[^0-9]\([0-9][0-9]*\.[0-9][0-9]*\).*/\1/p' | head -n1)
    log_info "Используется компилятор: ${COMPILER} версии ${version:-unknown}"

    if [[ ! -d "${SRC_DIR}" ]]; then
        log_error "Директория исходных файлов '${SRC_DIR}' не найдена."
        exit 1
    fi
    if [[ ! -d "${INCLUDE_DIR}" ]]; then
        log_error "Директория заголовочных файлов '${INCLUDE_DIR}' не найдена."
        exit 1
    fi

    log_success "Все зависимости удовлетворены."
}

# ============================================================================
# Очистка
# ============================================================================
clean_artifacts() {
    log_info "Очистка артефактов сборки..."

    if [[ -f "${OUTPUT_FILE}" ]]; then
        rm -f "${OUTPUT_FILE}"
        log_info "Удален: ${OUTPUT_FILE}"
    fi

    find . -maxdepth 2 -name "*.o" -type f -delete 2>/dev/null || true
    find . -maxdepth 2 -name "*.tmp" -type f -delete 2>/dev/null || true

    log_success "Очистка завершена."
}

# ============================================================================
# Сборка
# ============================================================================
build_project() {
    local verbose=false
    if [[ "${1:-}" == "--verbose" ]]; then
        verbose=true
    fi

    log_info "Начало сборки проекта '${PROJECT_NAME}'..."
    log_info "Компилятор: ${COMPILER}"
    log_info "Стандарт: C++${CXX_STANDARD}"
    log_info "Флаги: ${CXX_FLAGS[*]}"

    # Список исходников
    local src_files=()
    for file in "${SRC_DIR}"/*.cpp; do
        [[ -f "${file}" ]] && src_files+=("${file}")
    done

    if [[ ${#src_files[@]} -eq 0 ]]; then
        log_error "Исходные файлы не найдены в директории '${SRC_DIR}'."
        exit 1
    fi

    log_info "Найдены исходные файлы: ${src_files[*]}"

    # Команда компиляции — массивом, без eval
    local compile_cmd=("${COMPILER}" "${CXX_FLAGS[@]}" "-I${INCLUDE_DIR}")
    compile_cmd+=("${src_files[@]}")
    compile_cmd+=("-o" "${OUTPUT_FILE}")

    if [[ "${verbose}" == true ]]; then
        log_info "Команда компиляции: ${compile_cmd[*]}"
    fi

    if "${compile_cmd[@]}"; then
        log_success "Сборка завершена успешно: ${OUTPUT_FILE}"

        if [[ -f "${OUTPUT_FILE}" ]]; then
            local file_size
            file_size=$(stat -c%s "${OUTPUT_FILE}" 2>/dev/null || stat -f%z "${OUTPUT_FILE}" 2>/dev/null || echo "?")
            log_info "Размер исполняемого файла: ${file_size} байт"
        fi
    else
        log_error "Ошибка компиляции. Проверьте исходный код."
        exit 1
    fi
}

# ============================================================================
# main
# ============================================================================
main() {
    # Переходим в директорию скрипта, чтобы относительные пути работали
    local script_dir
    script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
    cd "${script_dir}"

    local clean_only=false
    local verbose=false

    while [[ $# -gt 0 ]]; do
        case $1 in
            -h|--help)    show_help; exit 0 ;;
            -c|--clean)   clean_only=true; shift ;;
            -v|--verbose) verbose=true; shift ;;
            *)            log_error "Неизвестная опция: $1"; show_help; exit 1 ;;
        esac
    done

    check_dependencies
    clean_artifacts

    if [[ "${clean_only}" == true ]]; then
        exit 0
    fi

    if [[ "${verbose}" == true ]]; then
        build_project "--verbose"
    else
        build_project
    fi

    log_success "Проект '${PROJECT_NAME}' успешно собран."
    log_info "Запуск: ./${OUTPUT_FILE} [путь_к_конфигу]"
}

main "$@"
