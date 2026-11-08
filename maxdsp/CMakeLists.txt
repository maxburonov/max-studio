# Max Studio's own plug-ins' DSP (Max Glow, Max Breath, the compressor models, Auto FX): standard C++20 only, no JUCE,
# so each part is tested on its own. (It lived in mspitch/dsp until Max Pitch left the DAW, 2026-11-08.)
cmake_minimum_required(VERSION 3.22)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(MaxDsp LANGUAGES CXX)          # built on its own (the tests); in Max Studio it is a subdirectory
endif()

add_library(maxdsp STATIC src/BreathControl.cpp src/Enhancer.cpp src/CompModel.cpp src/AutoFx.cpp)
target_compile_features(maxdsp PUBLIC cxx_std_20)
target_include_directories(maxdsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
set_target_properties(maxdsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
if (NOT MSVC)
    target_compile_options(maxdsp PRIVATE -Wall -Wextra)
endif()

# tests (Catch2 v3, BSL-1.0, vendored as the amalgamated build): on their own always, inside Max Studio when asked
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    option(MAXDSP_TESTS "Build the Max Studio DSP unit tests" ON)
else()
    option(MAXDSP_TESTS "Build the Max Studio DSP unit tests" OFF)
endif()
if (MAXDSP_TESTS)
    add_library(maxdsp_catch2 STATIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/catch2/catch_amalgamated.cpp)
    target_include_directories(maxdsp_catch2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/catch2)
    target_compile_features(maxdsp_catch2 PUBLIC cxx_std_20)
    add_executable(maxdsp_tests tests/test_breathcontrol.cpp tests/test_enhancer.cpp tests/test_compmodel.cpp tests/test_autofx.cpp)
    target_link_libraries(maxdsp_tests PRIVATE maxdsp maxdsp_catch2)
endif()
