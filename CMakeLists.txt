cmake_minimum_required(VERSION 3.22)

# Universal binary (Apple Silicon + Intel). Override with -DCMAKE_OSX_ARCHITECTURES=arm64
if(NOT DEFINED CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(AEDMixCheck VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Pure C++ DSP library (no JUCE). Shared by the plugin and the test app.
# ---------------------------------------------------------------------------
add_library(mixcheck_dsp STATIC
    src/dsp/MixCheckEngine.cpp
    src/dsp/LoudnessMeter.cpp)
target_include_directories(mixcheck_dsp PUBLIC src/dsp)
set_target_properties(mixcheck_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
# Offline console test app
# ---------------------------------------------------------------------------
add_executable(mixcheck_tests tests/mixcheck_tests.cpp)
target_link_libraries(mixcheck_tests PRIVATE mixcheck_dsp)

# ---------------------------------------------------------------------------
# JUCE + VST3 plugin
# ---------------------------------------------------------------------------
option(MIXCHECK_BUILD_PLUGIN "Build the VST3 plugin (fetches JUCE)" ON)
if(MIXCHECK_BUILD_PLUGIN)
    include(FetchContent)
    # Reuse a local checkout in tools/JUCE when present (saves re-downloading).
    if(EXISTS "${CMAKE_SOURCE_DIR}/tools/JUCE/CMakeLists.txt" AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_JUCE)
        set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_SOURCE_DIR}/tools/JUCE")
    endif()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW TRUE
        GIT_PROGRESS TRUE)
    FetchContent_MakeAvailable(JUCE)

    juce_add_plugin(AEDMixCheck
        COMPANY_NAME "AED"
        PLUGIN_MANUFACTURER_CODE Aedm
        PLUGIN_CODE Amck
        FORMATS VST3
        PRODUCT_NAME "AED MixCheck"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Analyzer)

    target_sources(AEDMixCheck PRIVATE
        src/plugin/PluginProcessor.cpp
        src/plugin/PluginEditor.cpp)

    target_compile_definitions(AEDMixCheck PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(AEDMixCheck
        PRIVATE
            mixcheck_dsp
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# ---------------------------------------------------------------------------
# UI snapshot tool (renders the editor to tests/results/ui_snapshot.png)
# ---------------------------------------------------------------------------
if(MIXCHECK_BUILD_PLUGIN)
    juce_add_console_app(mixcheck_snapshot PRODUCT_NAME "mixcheck_snapshot")
    target_sources(mixcheck_snapshot PRIVATE
        tests/ui_snapshot.cpp
        src/plugin/PluginProcessor.cpp
        src/plugin/PluginEditor.cpp)
    target_include_directories(mixcheck_snapshot PRIVATE src/plugin)
    target_compile_definitions(mixcheck_snapshot PRIVATE
        JucePlugin_Name="AED MixCheck" JucePlugin_VersionString="1.0.0"
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(mixcheck_snapshot PRIVATE mixcheck_dsp juce::juce_audio_utils
        juce::juce_recommended_config_flags)
endif()
