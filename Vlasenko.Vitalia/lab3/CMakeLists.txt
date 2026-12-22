cmake_minimum_required(VERSION 3.16)

project(lab3 VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

include(CTest)

add_library(parallel_structures STATIC
    src/spsc_queue.cpp
    src/lock_free_stack.cpp
    src/workload.cpp
)

target_include_directories(parallel_structures PUBLIC include)
target_link_libraries(parallel_structures PUBLIC Threads::Threads)
target_compile_options(parallel_structures PRIVATE
    -Wall -Wextra -Wpedantic
)

add_executable(lab3_benchmark
    benchmark/main.cpp
    benchmark/benchmark.cpp
)

target_link_libraries(lab3_benchmark PRIVATE parallel_structures)
target_compile_options(lab3_benchmark PRIVATE
    -Wall -Wextra -Wpedantic
)

if(BUILD_TESTING)
    add_executable(test_spsc_queue tests/test_spsc_queue.cpp)
    target_link_libraries(test_spsc_queue PRIVATE parallel_structures)
    target_compile_options(test_spsc_queue PRIVATE
        -Wall -Wextra -Wpedantic
    )

    add_executable(test_lock_free_stack tests/test_lock_free_stack.cpp)
    target_link_libraries(test_lock_free_stack PRIVATE parallel_structures)
    target_compile_options(test_lock_free_stack PRIVATE
        -Wall -Wextra -Wpedantic
    )

    add_test(NAME spsc_queue COMMAND test_spsc_queue)
    add_test(NAME lock_free_stack COMMAND test_lock_free_stack)

        add_executable(test_concurrent tests/test_concurrent.cpp)
    target_link_libraries(test_concurrent PRIVATE parallel_structures)
    target_compile_options(test_concurrent PRIVATE
        -Wall -Wextra -Wpedantic
    )

    add_test(NAME concurrent COMMAND test_concurrent)

    set_tests_properties(concurrent PROPERTIES TIMEOUT 300)

        add_test(NAME benchmark_smoke
             COMMAND lab3_benchmark 1024 2)

    add_test(NAME benchmark_invalid_arguments
             COMMAND lab3_benchmark 0 2)

    set_tests_properties(benchmark_invalid_arguments
                         PROPERTIES WILL_FAIL TRUE)
endif()