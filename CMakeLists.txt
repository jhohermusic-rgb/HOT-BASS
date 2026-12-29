cmake_minimum_required(VERSION 3.22)
project(HotBass VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.8 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(HotBass
  PRODUCT_NAME "Hot Bass" COMPANY_NAME "HotBass"
  PLUGIN_MANUFACTURER_CODE Hotb PLUGIN_CODE Hbs1
  FORMATS VST3 IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT TRUE
  VST3_CATEGORIES Instrument Synth)
target_sources(HotBass PRIVATE Source/Plugin.cpp)
target_compile_definitions(HotBass PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(HotBass PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
