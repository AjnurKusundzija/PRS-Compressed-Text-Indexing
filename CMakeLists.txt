cmake_minimum_required(VERSION 3.20)
project(prs_compressed_text_indexing VERSION 0.1.0 LANGUAGES CXX)

set(FM_INDEX_UNROLL_FACTOR "1" CACHE STRING "Manual hot-loop unroll factor (1, 16 or 32)")
set_property(CACHE FM_INDEX_UNROLL_FACTOR PROPERTY STRINGS 1 16 32)
set(FM_INDEX_PREFETCH_DISTANCE "0" CACHE STRING "BWT software-prefetch distance in rows (0, 16, 32 or 64)")
set_property(CACHE FM_INDEX_PREFETCH_DISTANCE PROPERTY STRINGS 0 16 32 64)
if(NOT FM_INDEX_UNROLL_FACTOR MATCHES "^(1|16|32)$")
    message(FATAL_ERROR "FM_INDEX_UNROLL_FACTOR must be 1, 16 or 32")
endif()
if(NOT FM_INDEX_PREFETCH_DISTANCE MATCHES "^(0|16|32|64)$")
    message(FATAL_ERROR "FM_INDEX_PREFETCH_DISTANCE must be 0, 16, 32 or 64")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(fm_index
    src/suffix_array.cpp
    src/bwt.cpp
    src/c_table.cpp
    src/checkpoint_rank.cpp
    src/backward_search.cpp
    src/locate.cpp
    src/fm_index.cpp
)
target_include_directories(fm_index PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(fm_index PUBLIC cxx_std_17)
target_compile_definitions(fm_index PRIVATE
    FM_INDEX_UNROLL_FACTOR=${FM_INDEX_UNROLL_FACTOR}
    FM_INDEX_PREFETCH_DISTANCE=${FM_INDEX_PREFETCH_DISTANCE})

function(enable_project_warnings target)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
    endif()
endfunction()
enable_project_warnings(fm_index)

add_library(document_input
    src/document_input/txt_reader.cpp
    src/document_input/text_normalization.cpp
    src/document_input/document_loader.cpp
)
target_include_directories(document_input PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
enable_project_warnings(document_input)

add_executable(fm_index_cli app/main.cpp)
target_link_libraries(fm_index_cli PRIVATE fm_index document_input)
if(WIN32)
    target_link_libraries(fm_index_cli PRIVATE shell32)
endif()
enable_project_warnings(fm_index_cli)

# Performance measurements are kept in a separate executable so benchmarking
# does not change the interactive application or the sequential algorithm.
set(BENCHMARK_SOURCES
    benchmarks/bench.cpp
    benchmarks/benchmark_runner.cpp
    benchmarks/main.cpp
)

add_executable(benchmark ${BENCHMARK_SOURCES})
target_include_directories(benchmark PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks")
target_link_libraries(benchmark PRIVATE fm_index)
target_compile_definitions(benchmark PRIVATE BENCHMARK_MEMORY_TRACKING=1)
# Keep new and delete in the same runtime for heap accounting on MinGW.
if(MINGW)
    target_link_options(benchmark PRIVATE -static-libgcc -static-libstdc++)
endif()
enable_project_warnings(benchmark)

include(CTest)
if(BUILD_TESTING)
    add_executable(document_input_tests tests/document_input_tests.cpp)
    target_link_libraries(document_input_tests PRIVATE document_input fm_index)
    enable_project_warnings(document_input_tests)
    add_test(NAME document_input COMMAND document_input_tests)
    add_test(NAME document_cli COMMAND "${CMAKE_COMMAND}"
        "-DCLI=$<TARGET_FILE:fm_index_cli>"
        "-DTEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/document_cli_tests"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/document_cli_tests.cmake")
    add_executable(suffix_array_tests tests/suffix_array_tests.cpp)
    target_link_libraries(suffix_array_tests PRIVATE fm_index)
    enable_project_warnings(suffix_array_tests)
    add_test(NAME suffix_array COMMAND suffix_array_tests)

    add_executable(bwt_tests tests/bwt_tests.cpp)
    target_link_libraries(bwt_tests PRIVATE fm_index)
    enable_project_warnings(bwt_tests)
    add_test(NAME bwt COMMAND bwt_tests)

    add_executable(c_table_tests tests/c_table_tests.cpp)
    target_link_libraries(c_table_tests PRIVATE fm_index)
    enable_project_warnings(c_table_tests)
    add_test(NAME c_table COMMAND c_table_tests)

    add_executable(checkpoint_rank_tests tests/checkpoint_rank_tests.cpp)
    target_link_libraries(checkpoint_rank_tests PRIVATE fm_index)
    enable_project_warnings(checkpoint_rank_tests)
    add_test(NAME checkpoint_rank COMMAND checkpoint_rank_tests)

    add_executable(backward_search_tests tests/backward_search_tests.cpp)
    target_link_libraries(backward_search_tests PRIVATE fm_index)
    enable_project_warnings(backward_search_tests)
    add_test(NAME backward_search COMMAND backward_search_tests)

    add_executable(locate_tests tests/locate_tests.cpp)
    target_link_libraries(locate_tests PRIVATE fm_index)
    enable_project_warnings(locate_tests)
    add_test(NAME locate COMMAND locate_tests)

    add_executable(fm_index_tests tests/fm_index_tests.cpp)
    target_link_libraries(fm_index_tests PRIVATE fm_index)
    enable_project_warnings(fm_index_tests)
    add_test(NAME fm_index COMMAND fm_index_tests)

    add_test(NAME cli COMMAND "${CMAKE_COMMAND}"
        "-DCLI=$<TARGET_FILE:fm_index_cli>"
        "-DTEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cli_tests"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_tests.cmake"
    )

    add_test(NAME benchmark_cli COMMAND "${CMAKE_COMMAND}"
        "-DTIMING=$<TARGET_FILE:benchmark>"
        "-DTEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/benchmark_tests"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/benchmark_tests.cmake"
    )
endif()
