cmake_minimum_required(VERSION 3.16)
project(chat LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Werror)

find_package(Qt6 COMPONENTS Widgets QUIET)

if (Qt6_FOUND)
    set(QT_WIDGETS_TARGET Qt6::Widgets)
else()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets)
    set(QT_WIDGETS_TARGET Qt5::Widgets)
endif()

find_package(Threads REQUIRED)

# Автоматический поиск исходных файлов.
# GLOB_RECURSE - поиск файлов в указанном каталоге и всех его подкаталогах
# CONFIGURE_DEPENDS - проверка изменения списка файлов при последующих сборках.
file(GLOB_RECURSE ALL_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

set(COMMON_SOURCES ${ALL_SOURCES})

list(FILTER COMMON_SOURCES EXCLUDE REGEX
    "/(host|client)\\.cpp$"
)

# Исключаем реализации IPC из общей библиотеки.
list(FILTER COMMON_SOURCES EXCLUDE REGEX
    "/conn_[^/]+\\.cpp$"
)

# Библиотека логики
add_library(chat_logic STATIC ${COMMON_SOURCES})
target_include_directories(chat_logic PUBLIC include)
target_link_libraries(chat_logic PUBLIC Threads::Threads)

# Создаём отдельный список реализаций IPC.
set(CONN_SOURCES ${ALL_SOURCES})

# Оставляем только файлы conn_*.cpp.
list(FILTER CONN_SOURCES INCLUDE REGEX
    "/conn_[^/]+\\.cpp$"
)

# Перебираем найденные реализации IPC.
foreach(source IN LISTS CONN_SOURCES)
    get_filename_component(name "${source}" NAME_WE)
    string(REGEX REPLACE "^conn_" "" code "${name}")

    # Создаём отдельную библиотеку реализации IPC.
    add_library(${name} STATIC "${source}")
    target_include_directories(${name} PUBLIC include)

    target_link_libraries(${name}
        PUBLIC
        chat_logic
        rt
        Threads::Threads
    )

    add_executable(host_${code} src/host.cpp)

    target_link_libraries(host_${code}
        PRIVATE
        ${name}
        ${QT_WIDGETS_TARGET}
    )

    add_executable(client_${code} src/client.cpp)

    target_link_libraries(client_${code}
        PRIVATE
        ${name}
    )

endforeach()

# Тесты
include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

enable_testing()

file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
)

add_executable(unit_tests ${TEST_SOURCES})

target_link_libraries(unit_tests
    PRIVATE
    chat_logic
    GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(unit_tests)