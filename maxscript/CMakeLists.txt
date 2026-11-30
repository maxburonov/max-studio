# Max Script: Lua scripts for Max Studio (docs/script/PLAN.md). Standard C++20, no JUCE / Tracktion in it;
# Lua 5.4.7 (MIT, third_party/lua) without io / os / debug / package.
cmake_minimum_required(VERSION 3.22)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(MaxScript LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    option(MAXSCRIPT_TESTS "Build the Max Script unit tests" ON)
else()
    option(MAXSCRIPT_TESTS "Build the Max Script unit tests" OFF)
endif()

file(GLOB MAXSCRIPT_LUA_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lua/*.c)
# (compiled as C++, as the Lua authors allow: an error then unwinds with exceptions, so our C++ functions called from a
# script clean up their objects; with C's longjmp they would not)
set_source_files_properties(${MAXSCRIPT_LUA_SRC} PROPERTIES LANGUAGE CXX)
add_library(maxscript_lua STATIC ${MAXSCRIPT_LUA_SRC})
target_include_directories(maxscript_lua PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lua)
target_compile_options(maxscript_lua PRIVATE -w)       # (the Lua sources, as they are)

add_library(maxscript STATIC src/Sandbox.cpp src/Library.cpp)
target_include_directories(maxscript PUBLIC include)
target_compile_features(maxscript PUBLIC cxx_std_20)
target_link_libraries(maxscript PUBLIC maxscript_lua)

if (MAXSCRIPT_TESTS)
    add_library(maxscript_catch2 STATIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/catch2/catch_amalgamated.cpp)
    target_include_directories(maxscript_catch2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/catch2)
    target_compile_features(maxscript_catch2 PUBLIC cxx_std_20)
    add_executable(maxscript_tests tests/test_script.cpp)
    target_link_libraries(maxscript_tests PRIVATE maxscript maxscript_catch2)
endif()
