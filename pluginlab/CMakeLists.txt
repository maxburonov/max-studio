# Max Plugin Lab - a separate program (Windows: VST3; macOS: VST3 and Audio Units).
# Uses the JUCE copy inside tracktion_engine (JUCE 8: AGPLv3 / commercial; it carries the VST3 SDK (MIT) and the
# ASIO SDK (GPLv3 / Steinberg licence)). Build: see pluginlab/README.md.
cmake_minimum_required(VERSION 3.22)
project(MaxPluginLab VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "")
endif()
if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # one .exe, no runtime to install
endif()

add_subdirectory(../tracktion_engine/modules/juce ${CMAKE_BINARY_DIR}/juce)

juce_add_gui_app(MaxPluginLab
    PRODUCT_NAME "Max Plugin Lab"
    COMPANY_NAME "Max"
    BUNDLE_ID "uz.max.pluginlab"
    VERSION ${PROJECT_VERSION}
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/icon.png
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    MICROPHONE_PERMISSION_ENABLED FALSE)
juce_generate_juce_header(MaxPluginLab)
target_sources(MaxPluginLab PRIVATE src/Main.cpp src/PanelCaptureWin.cpp)
target_compile_definitions(MaxPluginLab PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_VST=0 JUCE_PLUGINHOST_LADSPA=0 JUCE_PLUGINHOST_LV2=0
    JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:MaxPluginLab,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:MaxPluginLab,JUCE_VERSION>")
target_link_libraries(MaxPluginLab PRIVATE
    juce::juce_audio_processors juce::juce_audio_utils juce::juce_audio_devices juce::juce_audio_formats
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

if (WIN32)
    target_compile_definitions(MaxPluginLab PRIVATE JUCE_ASIO=1 JUCE_WASAPI=1 JUCE_DIRECTSOUND=1)
    target_link_libraries(MaxPluginLab PRIVATE gdi32 user32)
elseif (APPLE)
    target_compile_definitions(MaxPluginLab PRIVATE JUCE_PLUGINHOST_AU=1)
    target_link_libraries(MaxPluginLab PRIVATE "-framework AudioUnit" "-framework AudioToolbox" "-framework CoreAudioKit")
else()
    # (the server: a compile check and a headless run under Xvfb)
    target_compile_definitions(MaxPluginLab PRIVATE JUCE_ALSA=0 JUCE_JACK=0 JUCE_PLUGINHOST_AU=0)
    if (EXISTS /home/claude/xstub)
        target_include_directories(MaxPluginLab PRIVATE /home/claude/xstub)
    endif()
    target_link_libraries(MaxPluginLab PRIVATE "-lrt" "-ldl" "-latomic")
endif()

# a small test effect (a compressor with presets, a mode switch and a mix) to try the lab end to end
option(MAXLAB_TEST_PLUGIN "Build the test plugin" OFF)
if (MAXLAB_TEST_PLUGIN)
    juce_add_plugin(MaxLabTestComp
        PRODUCT_NAME "Max Lab Test Comp"
        COMPANY_NAME "Max"
        PLUGIN_MANUFACTURER_CODE Maxs
        PLUGIN_CODE Mltc
        FORMATS VST3
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE)
    juce_generate_juce_header(MaxLabTestComp)
    target_sources(MaxLabTestComp PRIVATE test/TestComp.cpp)
    target_compile_definitions(MaxLabTestComp PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(MaxLabTestComp PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    if (UNIX AND NOT APPLE)
        target_compile_definitions(MaxLabTestComp PUBLIC JUCE_ALSA=0 JUCE_JACK=0)
        if (EXISTS /home/claude/xstub)
            target_include_directories(MaxLabTestComp PRIVATE /home/claude/xstub)
        endif()
    endif()
endif()
