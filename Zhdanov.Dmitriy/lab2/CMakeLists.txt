cmake_minimum_required(VERSION 3.16)
project(chat_lab2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Werror)

find_package(Qt6 COMPONENTS Widgets QUIET)
if(Qt6_FOUND)
    set(QT_WIDGETS Qt6::Widgets)
    set(QT_CORE Qt6::Core)
else()
    find_package(Qt5 REQUIRED COMPONENTS Widgets)
    set(QT_WIDGETS Qt5::Widgets)
    set(QT_CORE Qt5::Core)
endif()
find_package(Threads REQUIRED)

file(GLOB ROOT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
set(COMMON_SOURCES)
foreach(SOURCE ${ROOT_SOURCES})
    get_filename_component(SOURCE_NAME ${SOURCE} NAME)
    if(SOURCE_NAME MATCHES "^conn_")
        continue()
    endif()
    if(SOURCE_NAME STREQUAL "host.cpp" OR SOURCE_NAME STREQUAL "client.cpp")
        continue()
    endif()
    if(SOURCE_NAME STREQUAL "chat_server.cpp" OR SOURCE_NAME STREQUAL "main_window.cpp")
        continue()
    endif()
    list(APPEND COMMON_SOURCES ${SOURCE})
endforeach()

add_library(chat_common STATIC ${COMMON_SOURCES})
target_include_directories(chat_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_common PUBLIC Threads::Threads)

option(CHAT_BUILD_TESTS "Собирать тесты" ON)

if(CHAT_BUILD_TESTS)
    enable_testing()
endif()

file(GLOB CONN_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/conn_*.cpp")

foreach(CONN_SOURCE ${CONN_SOURCES})
    get_filename_component(CONN_FILE ${CONN_SOURCE} NAME_WE)
    string(REGEX REPLACE "^conn_" "" CONN_CODE ${CONN_FILE})

    add_executable(host_${CONN_CODE}
        host.cpp
        chat_server.cpp
        chat_server.h
        main_window.cpp
        main_window.h
        ${CONN_SOURCE}
    )
    target_compile_definitions(host_${CONN_CODE} PRIVATE CONN_CODE="${CONN_CODE}")
    target_link_libraries(host_${CONN_CODE} PRIVATE chat_common ${QT_WIDGETS})

    add_executable(client_${CONN_CODE}
        client.cpp
        ${CONN_SOURCE}
    )
    target_compile_definitions(client_${CONN_CODE} PRIVATE CONN_CODE="${CONN_CODE}")
    target_link_libraries(client_${CONN_CODE} PRIVATE chat_common)

    if(CHAT_BUILD_TESTS)
        add_executable(test_conn_${CONN_CODE}
            tests/unit/test_conn.cpp
            ${CONN_SOURCE}
        )
        target_link_libraries(test_conn_${CONN_CODE} PRIVATE chat_common)
        add_test(NAME unit_conn_${CONN_CODE} COMMAND test_conn_${CONN_CODE})

        add_test(NAME integration_${CONN_CODE}
            COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/test_chat.sh
                    $<TARGET_FILE:host_${CONN_CODE}> $<TARGET_FILE:client_${CONN_CODE}>)
        set_tests_properties(integration_${CONN_CODE} PROPERTIES
            RUN_SERIAL TRUE
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endforeach()

if(CHAT_BUILD_TESTS)
    add_executable(test_protocol tests/unit/test_protocol.cpp)
    target_link_libraries(test_protocol PRIVATE chat_common)
    add_test(NAME unit_protocol COMMAND test_protocol)

    add_executable(test_semaphore tests/unit/test_semaphore.cpp)
    target_link_libraries(test_semaphore PRIVATE chat_common)
    add_test(NAME unit_semaphore COMMAND test_semaphore)

    add_executable(test_chat_log tests/unit/test_chat_log.cpp)
    target_link_libraries(test_chat_log PRIVATE chat_common)
    add_test(NAME unit_chat_log COMMAND test_chat_log)

    add_executable(test_chat_server_mq
        tests/unit/test_chat_server.cpp
        chat_server.cpp
        chat_server.h
        conn_mq.cpp
    )
    target_link_libraries(test_chat_server_mq PRIVATE chat_common ${QT_CORE})
    add_test(NAME unit_chat_server_mq COMMAND test_chat_server_mq)

    if(TARGET host_mq AND TARGET client_mq AND TARGET host_fifo AND TARGET client_fifo)
        add_test(NAME integration_timeout
            COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/test_timeout.sh
                    $<TARGET_FILE:host_mq> $<TARGET_FILE:client_mq>
                    $<TARGET_FILE:host_fifo> $<TARGET_FILE:client_fifo>)
        set_tests_properties(integration_timeout PROPERTIES
            RUN_SERIAL TRUE
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()

    if(TARGET host_mq AND TARGET client_mq)
        add_test(NAME integration_idle
            COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/test_idle.sh
                    $<TARGET_FILE:host_mq> $<TARGET_FILE:client_mq>)
        set_tests_properties(integration_idle PROPERTIES
            RUN_SERIAL TRUE
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()
