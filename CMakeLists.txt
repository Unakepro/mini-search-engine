cmake_minimum_required(VERSION 3.24)
project(search_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(${PROJECT_NAME} 
    src/main.cpp
    src/document_loader.cpp
    src/tokenizer.cpp
    src/inverted_index.cpp
    src/search_engine.cpp
)


include(CTest)

if(BUILD_TESTING)
    include(FetchContent)

    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.15.0
        GIT_SHALLOW TRUE
    )

    FetchContent_MakeAvailable(Catch2)

    add_executable(mini_search_tests
        tests/mini_search_tests.cpp
        src/tokenizer.cpp
        src/inverted_index.cpp
        src/search_engine.cpp
        src/document_loader.cpp
    )

    target_include_directories(mini_search_tests PRIVATE src)
    target_link_libraries(mini_search_tests PRIVATE Catch2::Catch2WithMain)

    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
    include(Catch)
    catch_discover_tests(mini_search_tests)
endif()
