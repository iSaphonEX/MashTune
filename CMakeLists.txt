cmake_minimum_required(VERSION 3.22)
project(MashTune VERSION 0.0.4)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
)

FetchContent_Declare(
    rubberband
    GIT_REPOSITORY https://github.com/breakfastquay/rubberband.git
    GIT_TAG v4.0.0
)

FetchContent_MakeAvailable(JUCE rubberband)

# Собираем Rubber Band v4.0.0 как отдельную статическую библиотеку (C++14 для полной совместимости с MSVC)
add_library(rubberband_lib STATIC
    "${rubberband_SOURCE_DIR}/single/RubberBandSingle.cpp"
)

target_include_directories(rubberband_lib SYSTEM PUBLIC
    "${rubberband_SOURCE_DIR}"
)

set_target_properties(rubberband_lib PROPERTIES
    CXX_STANDARD 14
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

if(WIN32)
    target_compile_definitions(rubberband_lib PRIVATE _WIN32 NOMINMAX _USE_MATH_DEFINES)
endif()

if(MSVC)
    target_compile_options(rubberband_lib PRIVATE /W0 /O2)
else()
    target_compile_options(rubberband_lib PRIVATE -w -O3)
endif()

juce_add_plugin(MashTune
    COMPANY_NAME "MashTuneAudio"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE MshT
    PLUGIN_CODE Msh2
    FORMATS VST3 Standalone
    PRODUCT_NAME "MashTune"
)

target_sources(MashTune PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_include_directories(MashTune PRIVATE
    Source
)

target_compile_definitions(MashTune PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(MashTune PRIVATE
    rubberband_lib
    juce::juce_audio_utils
    juce::juce_dsp
PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
