cmake_minimum_required(VERSION 3.22)

# Universal binary on macOS (Apple Silicon + Intel) unless overridden
if(APPLE AND NOT DEFINED CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(RoboVox VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: use a local checkout if present, otherwise fetch it
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(ROBOVOX_FORMATS VST3 AU Standalone)
else()
    set(ROBOVOX_FORMATS VST3 Standalone)
endif()

set(ROBOVOX_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Parameters.cpp
    Source/Presets.cpp)

# ---------------------------------------------------------------------------
# Common setup for both plugin flavours
# ---------------------------------------------------------------------------
function(robovox_configure target is_instrument)
    target_sources(${target} PRIVATE ${ROBOVOX_SOURCES})
    target_include_directories(${target} PRIVATE Source)
    target_compile_definitions(${target} PUBLIC
        ROBOVOX_INSTRUMENT=${is_instrument}
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(${target}
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endfunction()

# Instrument version: put it on a MIDI track, feed your voice via sidechain
juce_add_plugin(RoboVox
    PRODUCT_NAME "RoboVox"
    COMPANY_NAME "RoboVox Audio"
    BUNDLE_ID com.robovox.robovox
    PLUGIN_MANUFACTURER_CODE Rbvx
    PLUGIN_CODE Rbvi
    FORMATS ${ROBOVOX_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "RoboVox processes your voice."
    COPY_PLUGIN_AFTER_BUILD FALSE)
robovox_configure(RoboVox 1)

# Effect version: put it on an audio (vocal) track, optionally route MIDI to it
juce_add_plugin(RoboVoxFX
    PRODUCT_NAME "RoboVox FX"
    COMPANY_NAME "RoboVox Audio"
    BUNDLE_ID com.robovox.robovoxfx
    PLUGIN_MANUFACTURER_CODE Rbvx
    PLUGIN_CODE Rbvf
    FORMATS ${ROBOVOX_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Pitch Shift
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "RoboVox processes your voice."
    COPY_PLUGIN_AFTER_BUILD FALSE)
robovox_configure(RoboVoxFX 0)

# ---------------------------------------------------------------------------
# Offline render/test tool (hosts the built VST3 and renders test signals)
# ---------------------------------------------------------------------------
option(ROBOVOX_BUILD_TESTS "Build the offline render test tool" OFF)
if(ROBOVOX_BUILD_TESTS)
    juce_add_console_app(RenderTest PRODUCT_NAME "RenderTest")
    target_sources(RenderTest PRIVATE tools/RenderTest.cpp)
    target_compile_definitions(RenderTest PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(RenderTest PRIVATE
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_recommended_config_flags)

    foreach(flavour IN ITEMS 0 1)
        set(snap GuiSnapshot${flavour})
        juce_add_console_app(${snap} PRODUCT_NAME "${snap}")
        target_sources(${snap} PRIVATE tools/GuiSnapshot.cpp ${ROBOVOX_SOURCES})
        target_include_directories(${snap} PRIVATE Source)
        target_compile_definitions(${snap} PRIVATE
            ROBOVOX_INSTRUMENT=${flavour} JucePlugin_Name="RoboVox"
            JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
        target_link_libraries(${snap} PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    endforeach()
endif()
