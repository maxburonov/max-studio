cmake_minimum_required(VERSION 3.22)
project(MaxStudio VERSION 0.1.121)

set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE INTERNAL "")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE INTERNAL "")

add_subdirectory(tracktion_engine/modules/juce ./build_juce)
# ARA 2 (Melodyne, VocAlign, RePitch...): Celemony's open ARA SDK, bundled in ara_sdk/
juce_set_ara_sdk_path ("${CMAKE_CURRENT_SOURCE_DIR}/ara_sdk")
add_subdirectory(tracktion_engine/modules ./build_tracktion)
# Max Studio Pitch: the pitch editor engine (standard C++20, no JUCE; the editor UI is src/PitchEditor.h)
add_subdirectory(maxdsp)          # our plug-ins' DSP (Max Pitch left the DAW 2026-11-08: a separate program now)
add_subdirectory(maxscript)       # Lua scripts (docs/script/PLAN.md): sandbox, duplicate-free library; Lua 5.4.7 (MIT) in third_party/lua
add_subdirectory(maxengine)       # our own engine (docs/engine/PLAN.md): standard C++20, growing part by part

# Max Yardstick (docs/engine/PLAN.md part 0): Tracktion's reference renders of the engine test projects. Not part of
# the app: built only when asked (-DMAX_YARDSTICK=ON, target MaxYardstick); see tests/engine/run.sh
option(MAX_YARDSTICK "Build the engine yardstick (Tracktion reference renders)" OFF)
if (MAX_YARDSTICK)
    juce_add_console_app(MaxYardstick PRODUCT_NAME "max_yardstick" NEEDS_CURL FALSE NEEDS_WEB_BROWSER FALSE)
    juce_generate_juce_header(MaxYardstick)
    target_sources(MaxYardstick PRIVATE tools/yardstick/Yardstick.cpp)
    target_compile_features(MaxYardstick PRIVATE cxx_std_20)
    target_compile_definitions(MaxYardstick PRIVATE JUCE_PLUGINHOST_AU=0 JUCE_PLUGINHOST_VST3=0 JUCE_PLUGINHOST_LADSPA=0
        JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_STRICT_REFCOUNTEDPOINTER=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(MaxYardstick PRIVATE tracktion::tracktion_core tracktion::tracktion_engine tracktion::tracktion_graph
        juce::juce_audio_devices juce::juce_audio_processors juce::juce_audio_utils juce::juce_recommended_config_flags)
    if (NOT APPLE)      # (the server: no ALSA / JACK headers; renders need no audio device)
        set_property(SOURCE tracktion_engine/modules/juce/modules/juce_audio_devices/juce_audio_devices.cpp
                     APPEND PROPERTY COMPILE_DEFINITIONS JUCE_ALSA=0 JUCE_JACK=0)
        target_link_libraries(MaxYardstick PRIVATE "-latomic")
    endif()
endif()

# Info.plist keys an Xcode build always has. Some plugin GUIs (e.g. Waves, Metal based)
# decide how to draw from DTSDKName etc.; without them their window can stay white.
set(MS_PLIST "")
if (APPLE)
    execute_process(COMMAND xcrun --sdk macosx --show-sdk-version OUTPUT_VARIABLE MS_SDK_VER OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND xcrun --sdk macosx --show-sdk-build-version OUTPUT_VARIABLE MS_SDK_BUILD OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND xcodebuild -version OUTPUT_VARIABLE MS_XC OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    string(REGEX MATCH "Xcode ([0-9]+)\\.([0-9]+)" _ "${MS_XC}")
    set(MS_XCODE "")
    if (CMAKE_MATCH_1)
        math(EXPR MS_XCODE "${CMAKE_MATCH_1} * 100 + ${CMAKE_MATCH_2} * 10")
        if (MS_XCODE LESS 1000)
            set(MS_XCODE "0${MS_XCODE}")
        endif()
    endif()
    if (NOT MS_SDK_VER)
        set(MS_SDK_VER "14.0")
    endif()
    set(MS_PLIST "<plist><dict>
<key>DTSDKName</key><string>macosx${MS_SDK_VER}</string>
<key>DTSDKBuild</key><string>${MS_SDK_BUILD}</string>
<key>DTPlatformName</key><string>macosx</string>
<key>DTPlatformVersion</key><string>${MS_SDK_VER}</string>
<key>DTPlatformBuild</key><string>${MS_SDK_BUILD}</string>
<key>DTCompiler</key><string>com.apple.compilers.llvm.clang.1_0</string>
<key>DTXcode</key><string>${MS_XCODE}</string>
<key>LSMinimumSystemVersion</key><string>13.0</string>
<key>NSSupportsAutomaticGraphicsSwitching</key><true/>
<key>CFBundleDocumentTypes</key><array><dict>
  <key>CFBundleTypeName</key><string>Max Studio Project</string>
  <key>CFBundleTypeRole</key><string>Editor</string>
  <key>LSHandlerRank</key><string>Owner</string>
  <key>CFBundleTypeIconFile</key><string>ProjectIcon</string>
  <key>CFBundleTypeExtensions</key><array><string>maxs</string></array>
  <key>LSItemContentTypes</key><array><string>uz.max.maxstudio.project</string></array>
</dict></array>
<key>UTExportedTypeDeclarations</key><array><dict>
  <key>UTTypeIdentifier</key><string>uz.max.maxstudio.project</string>
  <key>UTTypeDescription</key><string>Max Studio Project</string>
  <key>UTTypeIconFile</key><string>ProjectIcon</string>
  <key>UTTypeConformsTo</key><array><string>public.data</string><string>public.content</string></array>
  <key>UTTypeTagSpecification</key><dict><key>public.filename-extension</key><array><string>maxs</string></array></dict>
</dict></array>
</dict></plist>")
endif()

juce_add_gui_app(MaxStudio
    PLIST_TO_MERGE "${MS_PLIST}"
    PRODUCT_NAME "Max Studio"
    COMPANY_NAME "Max"
    BUNDLE_ID "uz.max.maxstudio"
    VERSION ${PROJECT_VERSION}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/AppIcon.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Max Studio records audio from your interface."
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    PLUGINHOST_AU TRUE)

juce_generate_juce_header(MaxStudio)

file(GLOB MS_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.h)
target_sources(MaxStudio PRIVATE ${MS_SOURCES})

juce_add_binary_data(MaxStudioData HEADER_NAME MaxStudioData.h NAMESPACE MaxStudioData SOURCES
    resources/AppIcon.png
    resources/Logo.png
    resources/Kick.wav
    resources/Clap.wav
    resources/HatClosed.wav
    resources/HatOpen.wav
    resources/Snare.wav
    resources/Rim.wav
    resources/Perc.wav
    resources/Bass808.wav
    resources/BasicPitch.onnx
    resources/rackfaces/VCC_Channel.png
    resources/rackfaces/FG-S.png
    resources/rackfaces/FG-N.png
    resources/rackfaces/FG-Stress.png
    resources/rackfaces/Revival.png
    resources/rackfaces/Trimmer.png
    resources/rackfaces/VCC_MixBuss.png
    resources/rackfaces/FG-116.png
    resources/rackfaces/FG-116_Modern.png
    resources/rackfaces/FG-116_Vintage.png
    resources/rackfaces/FG-2A.png
    resources/rackfaces/FG-401.png
    resources/rackfaces/Custom_Opto.png
    resources/rackfaces/U73b.png
    resources/rackfaces/The_Monster.png
    resources/rackfaces/Hollywood.png
    resources/rackfaces/London.png
    resources/rackfaces/New_York.png
    resources/rackfaces/FG-A.png
    resources/rackfaces/CS-EQ.png
    resources/rackfaces/CS-Lift.png
    resources/rackfaces/AirEQ_Air.png
    resources/rackfaces/AirEQ_Earth.png
    resources/rackfaces/Gate_Classic.png
    resources/rackfaces/Gate_Drums.png
    resources/rackfaces/FG-Bomber.png
    resources/rackfaces/FG-73.png
    resources/rackfaces/FG-76.png
    resources/rackfaces/Blackbird_Studio.png
    resources/rackfaces/Classic_Instruments.png
    resources/rackfaces/Classic_Tubes.png
    resources/rackmics/Blackbird_Studio__B-12.png
    resources/rackmics/Blackbird_Studio__B-251.png
    resources/rackmics/Blackbird_Studio__B-47.png
    resources/rackmics/Blackbird_Studio__B-49.png
    resources/rackmics/Blackbird_Studio__B-67.png
    resources/rackmics/Classic_Instruments__S-12.png
    resources/rackmics/Classic_Instruments__S-121_Dynamic.png
    resources/rackmics/Classic_Instruments__S-414_Dynamic.png
    resources/rackmics/Classic_Instruments__S-421.png
    resources/rackmics/Classic_Instruments__S-57_Vintage.png
    resources/rackmics/Classic_Instruments__S-Custom_Tom.png
    resources/rackmics/Classic_Tubes__FG-251.png
    resources/rackmics/Classic_Tubes__FG-269.png
    resources/rackmics/Classic_Tubes__FG-44.png
    resources/rackmics/Classic_Tubes__FG-47.png
    resources/rackmics/Classic_Tubes__FG-49.png
    resources/rackmics/Classic_Tubes__FG-M7.png)

target_compile_features(MaxStudio PRIVATE cxx_std_20)
set_target_properties(MaxStudio PROPERTIES C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)

target_compile_definitions(MaxStudio PRIVATE
    JUCE_PLUGINHOST_AU=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="Max Studio"
    JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
    TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
    TRACKTION_ENABLE_CONTROL_SURFACES=1
    JUCE_PLUGINHOST_ARA=1
    TRACKTION_ENABLE_ARA=1)

target_link_libraries(MaxStudio PRIVATE
    MaxStudioData
    maxdsp
    maxvocal
    maxengine
    maxscript
    juce_ara_sdk
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)

# Max Bridge: runs Intel-only VST3 plugins in their own x86-64 process (Rosetta), like Reaper's bridge
juce_add_gui_app(MaxBridge
    PRODUCT_NAME "Max Bridge"
    COMPANY_NAME "Max"
    BUNDLE_ID "uz.max.maxbridge"
    VERSION ${PROJECT_VERSION}
    PLIST_TO_MERGE "<plist><dict><key>LSUIElement</key><true/></dict></plist>"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)
juce_generate_juce_header(MaxBridge)
target_sources(MaxBridge PRIVATE src/bridge/BridgeMain.cpp)
target_compile_features(MaxBridge PRIVATE cxx_std_20)
target_compile_definitions(MaxBridge PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LADSPA=0 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
    JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(MaxBridge PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_recommended_config_flags)
if (APPLE)
    # AU hosting in the helper (Intel AUs load into the x86-64 helper itself); VST2 is our own host (no SDK)
    target_compile_definitions(MaxBridge PRIVATE JUCE_PLUGINHOST_AU=1)
    set_source_files_properties(src/bridge/BridgeMain.cpp PROPERTIES COMPILE_FLAGS "-x objective-c++")
    target_link_libraries(MaxBridge PRIVATE "-framework Cocoa" "-framework AudioUnit" "-framework AudioToolbox" "-framework CoreAudioKit")
    set_target_properties(MaxBridge PROPERTIES OSX_ARCHITECTURES "x86_64")
    # the helper goes inside Max Studio.app/Contents/Helpers
    add_dependencies(MaxStudio MaxBridge)
    add_custom_command(TARGET MaxStudio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:MaxStudio>/Contents/Helpers"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_BUNDLE_DIR:MaxStudio>/Contents/Helpers/Max Bridge.app"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:MaxBridge>" "$<TARGET_BUNDLE_DIR:MaxStudio>/Contents/Helpers/Max Bridge.app")
endif()
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(MaxBridge PRIVATE JUCE_ALSA=0 JUCE_JACK=0 JUCE_PLUGINHOST_AU=0)
    target_link_libraries(MaxBridge PRIVATE "-lrt" "-ldl")
    target_include_directories(MaxBridge PRIVATE /home/claude/xstub)
    target_link_libraries(MaxBridge PRIVATE "-latomic")
    add_dependencies(MaxStudio MaxBridge)
endif()

# ONNX Runtime (neural models: Stem Splitter, chords). Mac: CoreML -> Neural Engine + GPU. Taken from
# third_party/onnxruntime, downloaded there from GitHub the first time; without it the app builds without them.
set(ORT_VERSION 1.20.1)
if (APPLE)
    set(ORT_PKG onnxruntime-osx-universal2-${ORT_VERSION})
else()
    set(ORT_PKG onnxruntime-linux-x64-${ORT_VERSION})
endif()
set(ORT_ROOT ${CMAKE_SOURCE_DIR}/third_party/onnxruntime/${ORT_PKG})
if (NOT EXISTS ${ORT_ROOT}/include/onnxruntime_cxx_api.h AND NOT MAXSTUDIO_NO_NEURAL)
    set(ORT_TGZ ${CMAKE_SOURCE_DIR}/third_party/onnxruntime/${ORT_PKG}.tgz)
    if (NOT EXISTS ${ORT_TGZ})
        message(STATUS "Downloading ONNX Runtime ${ORT_VERSION}")
        file(DOWNLOAD https://github.com/microsoft/onnxruntime/releases/download/v${ORT_VERSION}/${ORT_PKG}.tgz ${ORT_TGZ} STATUS ORT_DL)
        list(GET ORT_DL 0 ORT_DL_CODE)
        if (NOT ORT_DL_CODE EQUAL 0)
            file(REMOVE ${ORT_TGZ})
        endif()
    endif()
    if (EXISTS ${ORT_TGZ})
        file(ARCHIVE_EXTRACT INPUT ${ORT_TGZ} DESTINATION ${CMAKE_SOURCE_DIR}/third_party/onnxruntime)
    endif()
endif()
if (EXISTS ${ORT_ROOT}/include/onnxruntime_cxx_api.h AND NOT MAXSTUDIO_NO_NEURAL)
    message(STATUS "Neural models: ON (ONNX Runtime ${ORT_VERSION})")
    target_include_directories(MaxStudio PRIVATE ${ORT_ROOT}/include)
    target_compile_definitions(MaxStudio PRIVATE MAXSTUDIO_NEURAL=1)
    if (APPLE)
        set(ORT_LIB ${ORT_ROOT}/lib/libonnxruntime.${ORT_VERSION}.dylib)
        target_link_libraries(MaxStudio PRIVATE ${ORT_LIB} "-framework CoreML")
        set_target_properties(MaxStudio PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "@executable_path/../Frameworks")
        add_custom_command(TARGET MaxStudio POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:MaxStudio>/Frameworks"
            COMMAND ${CMAKE_COMMAND} -E copy ${ORT_LIB} "$<TARGET_BUNDLE_CONTENT_DIR:MaxStudio>/Frameworks/")
    else()
        target_link_libraries(MaxStudio PRIVATE ${ORT_ROOT}/lib/libonnxruntime.so)
        set_target_properties(MaxStudio PROPERTIES BUILD_RPATH ${ORT_ROOT}/lib)
    endif()
else()
    message(STATUS "Neural models: OFF (no ONNX Runtime)")
endif()

# LAME 4.0 (LGPL-2, The LAME Project): MP3 export. Built as its own shared library (libmp3lame) placed next to the
# app, so it stays a separate, replaceable library as the LGPL asks; no external encoder has to be installed.
set(LAME_DIR ${CMAKE_SOURCE_DIR}/third_party/lame-4.0)
if (EXISTS ${LAME_DIR}/include/lame.h)
    file(GLOB LAME_SRC ${LAME_DIR}/libmp3lame/*.c)
    add_library(mp3lame SHARED ${LAME_SRC})
    target_include_directories(mp3lame PRIVATE ${LAME_DIR} ${LAME_DIR}/libmp3lame PUBLIC ${LAME_DIR}/include)
    target_compile_definitions(mp3lame PRIVATE HAVE_CONFIG_H)
    if (NOT MSVC)
        target_compile_options(mp3lame PRIVATE -w)                    # (their code, their warnings)
    endif()
    if (NOT APPLE AND NOT WIN32)
        target_link_libraries(mp3lame PRIVATE m)
    endif()
    target_link_libraries(MaxStudio PRIVATE mp3lame)
    target_compile_definitions(MaxStudio PRIVATE MAXSTUDIO_LAME=1)
    if (APPLE)
        set_target_properties(mp3lame PROPERTIES INSTALL_NAME_DIR "@rpath" BUILD_WITH_INSTALL_NAME_DIR TRUE)
        set_target_properties(MaxStudio PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "@executable_path/../Frameworks")
        add_custom_command(TARGET MaxStudio POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:MaxStudio>/Frameworks"
            COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:mp3lame>" "$<TARGET_BUNDLE_CONTENT_DIR:MaxStudio>/Frameworks/")
    endif()
    message(STATUS "MP3 export: LAME 4.0 (libmp3lame, built in)")
endif()

if (APPLE)
    target_link_libraries(MaxStudio PRIVATE "-framework Accelerate" "-framework AppKit")
    # (OpenGL drawing was tried: JUCE paints on its own thread then, and it crashed in text layout - left out)
    target_sources(MaxStudio PRIVATE src/MacKeys.mm)
endif()

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Linux is only used as a compile/UI check build
    target_compile_definitions(MaxStudio PRIVATE JUCE_ALSA=0 JUCE_JACK=0)
    target_include_directories(MaxStudio PRIVATE /home/claude/xstub)
    target_link_libraries(MaxStudio PRIVATE "-latomic")
    target_compile_options(MaxStudio PRIVATE -Wno-unknown-pragmas)
endif()

# ---- Max Bridge test plugin, VST2 ABI (clean-room header). Linux: a .so the selftest loads through the helper;
# Mac: an x86-64 .vst bundle (Intel only, so Max Studio has to bridge it).
add_library(TestVst2Gain MODULE tests/plugins/TestVst2Gain.cpp)
set_target_properties(TestVst2Gain PROPERTIES CXX_VISIBILITY_PRESET hidden PREFIX "")
if (APPLE)
    set_target_properties(TestVst2Gain PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION vst OSX_ARCHITECTURES "x86_64"
        OUTPUT_NAME "Max Test VST2 Gain")
endif()
add_dependencies(MaxStudio TestVst2Gain)

# (Finder Quick Look extensions taken out 2026-11-11)
