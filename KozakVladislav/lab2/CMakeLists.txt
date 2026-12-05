cmake_minimum_required(VERSION 3.16)
project(local_chat LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-Wall -Werror)

find_package(Threads REQUIRED)
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

include(CTest)

set(source_dir "${CMAKE_CURRENT_SOURCE_DIR}/src")
file(GLOB sources CONFIGURE_DEPENDS
     "${source_dir}/*.cpp" "${source_dir}/*.cc" "${source_dir}/*.cxx" "${source_dir}/*.c")
set(transports ${sources})
list(FILTER transports INCLUDE REGEX "/conn_[^/]+$")
list(REMOVE_ITEM sources ${transports})
list(REMOVE_ITEM sources "${source_dir}/host.cpp" "${source_dir}/window.cpp")

add_library(chat_core OBJECT ${sources})
target_include_directories(chat_core PUBLIC "${source_dir}")
target_link_libraries(chat_core PUBLIC Threads::Threads)

if(BUILD_TESTING)
    add_executable(test_lifecycle tests/lifecycle.cpp src/process.cpp src/ipc.cpp)
    target_include_directories(test_lifecycle PRIVATE "${source_dir}")
    target_link_libraries(test_lifecycle PRIVATE Threads::Threads rt)
endif()

foreach(transport IN LISTS transports)
    get_filename_component(stem "${transport}" NAME_WE)
    string(REGEX REPLACE "^conn_" "" code "${stem}")
    add_library("${stem}" OBJECT "${transport}")
    target_link_libraries("${stem}" PUBLIC rt)

    set(host "host_${code}")
    add_executable("${host}" src/host.cpp src/window.cpp)
    target_compile_definitions("${host}" PRIVATE IPC_NAME="${code}")
    target_link_libraries("${host}" PRIVATE "${stem}" chat_core Qt${QT_VERSION_MAJOR}::Widgets)

    if(BUILD_TESTING)
        add_executable("test_${code}" tests/exchange.cpp)
        target_link_libraries("test_${code}" PRIVATE "${stem}" chat_core)
        add_test(NAME "exchange_${code}" COMMAND "test_${code}")
        set_tests_properties("exchange_${code}" PROPERTIES TIMEOUT 20)
        add_test(NAME "lifecycle_${code}" COMMAND test_lifecycle "$<TARGET_FILE:${host}>" "${code}")
        set_tests_properties("lifecycle_${code}" PROPERTIES TIMEOUT 85)
    endif()
endforeach()
