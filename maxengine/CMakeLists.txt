# Max Engine (docs/engine/PLAN.md): our own engine, standard C++20, no JUCE / Tracktion in it.
cmake_minimum_required(VERSION 3.22)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(MaxEngine LANGUAGES CXX)          # built on its own (the tools, the tests); in Max Studio a subdirectory
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    option(MAXENGINE_TESTS "Build the Max Engine tools and unit tests" ON)
else()
    option(MAXENGINE_TESTS "Build the Max Engine tools and unit tests" OFF)
endif()

add_library(maxengine STATIC src/Json.cpp src/Wav.cpp src/Project.cpp src/Render.cpp src/Tempo.cpp)
target_include_directories(maxengine PUBLIC include)
target_compile_features(maxengine PUBLIC cxx_std_20)

if (MAXENGINE_TESTS)
    add_executable(maxengine_tool tools/tool.cpp)
    target_link_libraries(maxengine_tool PRIVATE maxengine)
    add_library(maxengine_catch2 STATIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/catch2/catch_amalgamated.cpp)
    target_include_directories(maxengine_catch2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/catch2)
    target_compile_features(maxengine_catch2 PUBLIC cxx_std_20)
    add_executable(maxengine_tests tests/test_render.cpp tests/test_tempo.cpp)
    target_link_libraries(maxengine_tests PRIVATE maxengine maxengine_catch2)
endif()
