# Max Studio's own plug-ins' DSP (Max Glow, Max Breath, the compressor models, Auto FX): standard C++20 only, no JUCE,
# so each part is tested on its own. (It lived in mspitch/dsp until Max Pitch left the DAW, 2026-11-08.)
cmake_minimum_required(VERSION 3.22)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(MaxDsp LANGUAGES CXX)          # built on its own (the tests); in Max Studio it is a subdirectory
endif()

add_library(maxdsp STATIC src/BreathControl.cpp src/Enhancer.cpp src/CompModel.cpp src/AutoFx.cpp src/GBus.cpp src/AType.cpp src/Tape.cpp src/GateModel.cpp src/RackFilters.cpp src/RackEq.cpp src/FirConvolver.cpp src/RackCurve.cpp src/RackDyn.cpp src/RackModule.cpp src/RackCut.cpp src/RackVariant.cpp src/MaxVoice.cpp src/VoiceLearn.cpp src/VoiceTame.cpp src/VoiceColor.cpp src/VoiceSpace.cpp src/VoiceTune.cpp src/BeatTrack.cpp src/KeyFinder.cpp src/SongRead.cpp src/VoicePortrait.cpp src/MaxMatch.cpp)
target_include_directories(maxdsp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)          # pocketfft (BSD-3)
target_compile_features(maxdsp PUBLIC cxx_std_20)
target_include_directories(maxdsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
set_target_properties(maxdsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
if (NOT MSVC)
    target_compile_options(maxdsp PRIVATE -Wall -Wextra)
endif()

# Match to Reference (the one pitch render left in the DAW, user 2026-11-09): our own F0 tracker (pYIN + the MaxF0
# net), note split and PSOLA shifter, taken from the archived Max Pitch engine (branch archive/max-pitch-v1) - render
# only, no editor. pocketfft (BSD-3) from ../src, nlohmann/json (MIT) from ../third_party.
add_library(maxvocal STATIC src/vocal/Units.cpp src/vocal/WavIO.cpp src/vocal/Synth.cpp src/vocal/PYin.cpp src/vocal/Notes.cpp
            src/vocal/HarmonicNet.cpp src/vocal/MaxF0Weights.cpp src/vocal/PitchShifter.cpp src/vocal/WorldShifter.cpp src/vocal/HarmonicShifter.cpp
            src/vocal/VocalMatch.cpp src/vocal/Rebuild.cpp src/vocal/MatchCheck.cpp)
target_compile_features(maxvocal PUBLIC cxx_std_20)
target_include_directories(maxvocal PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)
target_include_directories(maxvocal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
set_target_properties(maxvocal PROPERTIES POSITION_INDEPENDENT_CODE ON)
if (NOT MSVC)
    target_compile_options(maxvocal PRIVATE -Wall -Wextra)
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
    add_executable(maxdsp_tests tests/test_breathcontrol.cpp tests/test_enhancer.cpp tests/test_compmodel.cpp tests/test_autofx.cpp tests/test_gbus.cpp tests/test_atype.cpp tests/test_tape.cpp tests/test_gatemodel.cpp tests/test_rackfilters.cpp tests/test_firconvolver.cpp tests/test_rackcurve.cpp tests/test_rackdyn.cpp tests/test_rackmodule.cpp tests/test_quantizegrid.cpp tests/test_soundfeatures.cpp tests/test_maxvoice.cpp tests/test_adaa.cpp tests/test_voicelearn.cpp tests/test_voicetame.cpp tests/test_voicecolor.cpp tests/test_voicespace.cpp tests/test_voicetune.cpp tests/test_beattrack.cpp tests/test_keyfinder.cpp tests/test_noteclean.cpp tests/test_songread.cpp
        tests/test_rackfixes.cpp tests/test_pluginfixes.cpp tests/test_code10fixes.cpp tests/test_voiceportrait.cpp tests/test_maxmatch.cpp)
    target_link_libraries(maxdsp_tests PRIVATE maxdsp maxdsp_catch2)
    add_executable(maxvocal_tests tests/test_vocalmatch.cpp)
    target_link_libraries(maxvocal_tests PRIVATE maxvocal maxdsp_catch2)
    add_executable(vocalmatch_gen tools/vocalmatch/vocalmatch_gen.cpp)
    target_compile_definitions(maxvocal PRIVATE MAXVOCAL_RESEARCH=1)   # research switches (environment) in this build only
    target_link_libraries(vocalmatch_gen PRIVATE maxvocal)
    add_executable(maxmatch_tool tools/maxmatch/maxmatch.cpp)            # Max Match on files (376)
    target_link_libraries(maxmatch_tool PRIVATE maxdsp maxvocal)
endif()
