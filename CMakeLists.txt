cmake_minimum_required(VERSION 3.24)
project(search_engine LANGUAGES C CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

set(UTF8PROC_INSTALL OFF CACHE BOOL "Do not install the bundled utf8proc dependency" FORCE)
set(UTF8PROC_ENABLE_TESTING OFF CACHE BOOL "Do not build utf8proc's upstream tests" FORCE)

FetchContent_Declare(
    utf8proc
    GIT_REPOSITORY https://github.com/JuliaStrings/utf8proc.git
    GIT_TAG e5e799221b45bbb90f5fdc5c69b6b8dfbf017e78
)

FetchContent_MakeAvailable(utf8proc)

option(MINI_SEARCH_WARNINGS_AS_ERRORS "Treat project compiler warnings as errors" OFF)
option(MINI_SEARCH_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(MINI_SEARCH_ENABLE_CLANG_TIDY "Run clang-tidy while compiling project targets" OFF)
option(MINI_SEARCH_BUILD_BENCHMARKS "Build the standalone benchmark executable" OFF)

add_library(mini_search_project_options INTERFACE)
target_compile_features(mini_search_project_options INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(mini_search_project_options INTERFACE /W4 /permissive-)

    if(MINI_SEARCH_WARNINGS_AS_ERRORS)
        target_compile_options(mini_search_project_options INTERFACE /WX)
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(
        mini_search_project_options
        INTERFACE
            -Wall
            -Wextra
            -Wpedantic
            -Wconversion
            -Wshadow
    )

    if(MINI_SEARCH_WARNINGS_AS_ERRORS)
        target_compile_options(mini_search_project_options INTERFACE -Werror)
    endif()
endif()

if(MINI_SEARCH_ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(
            mini_search_project_options
            INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer
        )
        target_link_options(
            mini_search_project_options
            INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer
        )
    else()
        message(FATAL_ERROR "Sanitizers are only configured for GCC and Clang")
    endif()
endif()

if(MINI_SEARCH_ENABLE_CLANG_TIDY)
    find_program(MINI_SEARCH_CLANG_TIDY_EXECUTABLE NAMES clang-tidy REQUIRED)
endif()

function(mini_search_enable_clang_tidy target_name)
    if(MINI_SEARCH_ENABLE_CLANG_TIDY)
        set_target_properties(
            ${target_name}
            PROPERTIES
                CXX_CLANG_TIDY
                    "${MINI_SEARCH_CLANG_TIDY_EXECUTABLE};--config-file=${CMAKE_CURRENT_SOURCE_DIR}/.clang-tidy"
        )
    endif()
endfunction()

add_library(search_core STATIC
    src/document_loader.cpp
    src/index_storage.cpp
    src/resource_limits.cpp
    src/tokenizer.cpp
    src/search_engine_storage.cpp
    src/search_engine.cpp
)

target_include_directories(search_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(search_core PUBLIC mini_search_project_options PRIVATE utf8proc)
mini_search_enable_clang_tidy(search_core)

add_library(terminal_output STATIC src/terminal_output.cpp)
target_include_directories(terminal_output PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(terminal_output PUBLIC mini_search_project_options)
mini_search_enable_clang_tidy(terminal_output)

add_library(search_cli STATIC src/cli_options.cpp)
target_include_directories(search_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(search_cli PUBLIC mini_search_project_options terminal_output)
mini_search_enable_clang_tidy(search_cli)

add_executable(${PROJECT_NAME} src/main.cpp)
target_link_libraries(${PROJECT_NAME} PRIVATE search_core search_cli)
mini_search_enable_clang_tidy(${PROJECT_NAME})

include(CTest)

if(BUILD_TESTING OR MINI_SEARCH_BUILD_BENCHMARKS)
    add_library(search_benchmark_support STATIC
        benchmarks/benchmark_options.cpp
        benchmarks/benchmark_statistics.cpp
        benchmarks/corpus_generator.cpp
    )
    target_include_directories(
        search_benchmark_support
        PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}/benchmarks
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(search_benchmark_support PUBLIC mini_search_project_options)
    mini_search_enable_clang_tidy(search_benchmark_support)
endif()

if(MINI_SEARCH_BUILD_BENCHMARKS)
    add_executable(search_benchmarks benchmarks/search_benchmark.cpp)
    target_link_libraries(
        search_benchmarks
        PRIVATE search_core search_benchmark_support terminal_output
    )
    mini_search_enable_clang_tidy(search_benchmarks)
endif()

if(BUILD_TESTING)
    find_package(Threads REQUIRED)

    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG 6ee0826dcae55ed1e06b2c5701981221e979e1e6
    )

    FetchContent_MakeAvailable(Catch2)

    add_executable(mini_search_tests
        tests/benchmark_options_tests.cpp
        tests/benchmark_statistics_tests.cpp
        tests/mini_search_tests.cpp
        tests/cli_options_tests.cpp
        tests/corpus_generator_tests.cpp
        tests/index_storage_tests.cpp
        tests/resource_limits_tests.cpp
        tests/search_engine_storage_tests.cpp
        tests/terminal_output_tests.cpp
    )

    target_link_libraries(
        mini_search_tests
        PRIVATE
            search_core
            search_cli
            search_benchmark_support
            Catch2::Catch2WithMain
            Threads::Threads
    )
    target_include_directories(
        mini_search_tests
        SYSTEM PRIVATE
            ${catch2_SOURCE_DIR}/src/catch2/..
            ${catch2_BINARY_DIR}/generated-includes
    )
    mini_search_enable_clang_tidy(mini_search_tests)

    add_test(NAME unit COMMAND mini_search_tests)

    add_test(
        NAME cli_integration
        COMMAND ${CMAKE_COMMAND}
            -DSEARCH_ENGINE=$<TARGET_FILE:${PROJECT_NAME}>
            -DCLI_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/cli-integration
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_integration.cmake
    )
endif()
