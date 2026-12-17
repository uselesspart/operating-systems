cmake_minimum_required(VERSION 3.16)
project(lab2_ipc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_definitions(_GNU_SOURCE)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)
find_package(Threads REQUIRED)

file(GLOB_RECURSE all_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
file(GLOB transports CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/conn_*.cpp")

set(host_main "${CMAKE_CURRENT_SOURCE_DIR}/src/host.cpp")
set(client_main "${CMAKE_CURRENT_SOURCE_DIR}/src/client.cpp")
set(host_ui "${CMAKE_CURRENT_SOURCE_DIR}/src/host_window.cpp")
list(REMOVE_ITEM all_sources ${transports} ${host_main} ${client_main} ${host_ui})

add_library(lab2_common OBJECT ${all_sources})
target_include_directories(lab2_common PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(lab2_common PRIVATE -Wall -Werror)
target_link_libraries(lab2_common PUBLIC Threads::Threads)

foreach(transport IN LISTS transports)
    get_filename_component(source_name "${transport}" NAME_WE)
    string(REGEX REPLACE "^conn_" "" type "${source_name}")

    add_library("conn_${type}" OBJECT "${transport}")
    target_include_directories("conn_${type}" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options("conn_${type}" PRIVATE -Wall -Werror)
    target_compile_definitions("conn_${type}" PRIVATE LAB_TRANSPORT="${type}")
    target_link_libraries("conn_${type}" PUBLIC Threads::Threads)

    add_executable("host_${type}" "${host_main}" "${host_ui}")
    target_compile_options("host_${type}" PRIVATE -Wall -Werror)
    target_link_libraries("host_${type}" PRIVATE "conn_${type}" lab2_common
                          Qt${QT_VERSION_MAJOR}::Widgets Threads::Threads)

    add_executable("client_${type}" "${client_main}")
    target_compile_options("client_${type}" PRIVATE -Wall -Werror)
    target_link_libraries("client_${type}" PRIVATE "conn_${type}" lab2_common
                          Threads::Threads)
endforeach()

option(BUILD_TESTS "Build unit tests" OFF)
if(BUILD_TESTS)
    add_executable(unit_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ipc.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/rules_test.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/ipc_test.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_main.cpp")
    target_include_directories(unit_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/support")
    target_compile_options(unit_tests PRIVATE -Wall -Werror)
    target_link_libraries(unit_tests PRIVATE Threads::Threads)
endif()