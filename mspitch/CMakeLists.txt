# Max Studio Pitch: the pitch editor's engine. core / analysis / tuning / dsp use only standard C++20 (no JUCE), so the
# same code goes into the V2 plugin and is tested on its own. The editor's UI lives in Max Studio (src/PitchEditor.h).
cmake_minimum_required(VERSION 3.22)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(MaxStudioPitch LANGUAGES CXX)          # built on its own (the tests); in Max Studio it is a subdirectory
endif()

set(MSPITCH_THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)

function(mspitch_lib name)
    add_library(${name} STATIC ${ARGN})
    target_compile_features(${name} PUBLIC cxx_std_20)
    target_include_directories(${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/${MSPITCH_DIR}/include)
    set_target_properties(${name} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if (NOT MSVC)
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
endfunction()

set(MSPITCH_DIR core)
mspitch_lib(mspitch_core core/src/Units.cpp core/src/WavIO.cpp core/src/Synth.cpp)
target_include_directories(mspitch_core PUBLIC ${MSPITCH_THIRD_PARTY})          # nlohmann/json (MIT)

set(MSPITCH_DIR analysis)
mspitch_lib(mspitch_analysis analysis/src/PYin.cpp analysis/src/Evaluate.cpp analysis/src/Notes.cpp analysis/src/Quality.cpp analysis/src/Sibilants.cpp)
target_include_directories(mspitch_analysis PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)   # pocketfft (BSD-3)
target_link_libraries(mspitch_analysis PUBLIC mspitch_core)

set(MSPITCH_DIR tuning)
mspitch_lib(mspitch_tuning tuning/src/Scale.cpp)
target_link_libraries(mspitch_tuning PUBLIC mspitch_core)

set(MSPITCH_DIR edit)
mspitch_lib(mspitch_edit edit/src/NoteEdits.cpp)
target_link_libraries(mspitch_edit PUBLIC mspitch_analysis mspitch_tuning)

set(MSPITCH_DIR dsp)
mspitch_lib(mspitch_dsp dsp/src/PitchShifter.cpp)
target_link_libraries(mspitch_dsp PUBLIC mspitch_core)
target_include_directories(mspitch_dsp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)        # pocketfft (BSD-3)

set(MSPITCH_DIR ml)
mspitch_lib(mspitch_ml ml/src/Model.cpp)
target_link_libraries(mspitch_ml PUBLIC mspitch_core)

if (MSPITCH_TESTS OR CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
# tools: the synthetic test signal writer (WAV + ground truth JSON) and the F0 benchmark
add_executable(mspitch_synth tools/mspitch_synth.cpp)
target_link_libraries(mspitch_synth PRIVATE mspitch_core)
add_executable(mspitch_bench tools/mspitch_bench.cpp)
target_link_libraries(mspitch_bench PRIVATE mspitch_analysis mspitch_dsp)
endif()

# tests (Catch2 v3, BSL-1.0, vendored as the amalgamated build)
# on its own the tests are built; inside Max Studio only when asked (-DMSPITCH_TESTS=ON), so the app build stays quick
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    option(MSPITCH_TESTS "Build the Max Studio Pitch unit tests" ON)
else()
    option(MSPITCH_TESTS "Build the Max Studio Pitch unit tests" OFF)
endif()
if (MSPITCH_TESTS)
    add_library(mspitch_catch2 STATIC ${MSPITCH_THIRD_PARTY}/catch2/catch_amalgamated.cpp)
    target_include_directories(mspitch_catch2 PUBLIC ${MSPITCH_THIRD_PARTY}/catch2)
    target_compile_features(mspitch_catch2 PUBLIC cxx_std_20)
    add_executable(mspitch_tests tests/test_units.cpp tests/test_synth.cpp tests/test_pyin.cpp tests/test_scale.cpp tests/test_notes.cpp tests/test_edits.cpp tests/test_psola.cpp tests/test_sibilants.cpp)
    target_link_libraries(mspitch_tests PRIVATE mspitch_catch2 mspitch_analysis mspitch_tuning mspitch_edit mspitch_dsp mspitch_ml)
    target_compile_definitions(mspitch_tests PRIVATE MSPITCH_PROFILES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/profiles")
    enable_testing()
    add_test(NAME mspitch_tests COMMAND mspitch_tests)
endif()
