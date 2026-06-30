cmake_minimum_required(VERSION 3.24)
project(search_engine LANGUAGES CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(${PROJECT_NAME} 
    src/main.cpp
    src/document_loader.cpp
    src/tokenizer.cpp
    src/inverted_index.cpp
    src/search_engine.cpp
)


enable_testing()

add_executable(mini_search_tests
    tests/mini_search_tests.cpp
    src/tokenizer.cpp
    src/inverted_index.cpp
    src/search_engine.cpp
    src/document_loader.cpp
)

target_include_directories(mini_search_tests PRIVATE src)

add_test(NAME mini_search_tests COMMAND mini_search_tests)