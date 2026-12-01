cmake_minimum_required(VERSION 3.22)
project(sPitch VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.6 GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(sPitch
    COMPANY_NAME "sPitch Audio"
    PLUGIN_MANUFACTURER_CODE SpAu
    PLUGIN_CODE Spch
    FORMATS VST3 Standalone
    PRODUCT_NAME "sPitch"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx "Pitch Shift"
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(sPitch PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/PresetManager.cpp)
target_include_directories(sPitch PRIVATE Source)
target_compile_definitions(sPitch PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(sPitch
    PRIVATE juce::juce_audio_utils
    PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# DSP verification (no JUCE needed):  cmake -DSPITCH_BUILD_TESTS=ON ..
option(SPITCH_BUILD_TESTS "Build offline DSP tests" OFF)
if(SPITCH_BUILD_TESTS)
    add_executable(engine_test Tests/engine_test.cpp)
    target_include_directories(engine_test PRIVATE Source)
endif()
