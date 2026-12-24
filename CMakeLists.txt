cmake_minimum_required(VERSION 3.22)
set(PLUGIN_VERSION "0.1.0" CACHE STRING "Set by GitHub Actions: goes up with every build")
project(Digivert VERSION ${PLUGIN_VERSION})

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    add_compile_options("$<$<CONFIG:Release>:/Zi>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>")
endif()

if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.15 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(DV_FORMATS VST3 AU)
else()
    set(DV_FORMATS VST3)
endif()

juce_add_plugin(Digivert
    COMPANY_NAME "KingDemitri"
    PLUGIN_MANUFACTURER_CODE Kdmt
    PLUGIN_CODE Dgvt
    FORMATS ${DV_FORMATS}
    PRODUCT_NAME "Digivert"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_generate_juce_header(Digivert)
target_sources(Digivert PRIVATE source/PluginProcessor.cpp source/PluginEditor.cpp source/Arrange.cpp source/ArrangePanel.cpp source/Tools.cpp source/ToolPanel.cpp)
target_include_directories(Digivert PRIVATE dsp source)
target_compile_definitions(Digivert PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
if(UNIX AND NOT APPLE)
    target_compile_definitions(Digivert PUBLIC JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XRENDER=0)
endif()
target_link_libraries(Digivert
    PRIVATE juce::juce_audio_processors juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(NOT WIN32)
    target_link_libraries(Digivert PUBLIC juce::juce_recommended_lto_flags)
endif()

option(DIGIVERT_BUILD_TESTS "Build the headless test apps" OFF)
if(DIGIVERT_BUILD_TESTS)
    add_executable(DigivertEngineTest tests/EngineTest.cpp)
    target_include_directories(DigivertEngineTest PRIVATE dsp)

    juce_add_console_app(DigivertTest PRODUCT_NAME "DigivertTest")
    juce_generate_juce_header(DigivertTest)
    target_sources(DigivertTest PRIVATE tests/PluginTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/Arrange.cpp source/ArrangePanel.cpp source/Tools.cpp source/ToolPanel.cpp)
    target_include_directories(DigivertTest PRIVATE dsp source)
    target_compile_definitions(DigivertTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="Digivert"
        JUCE_STANDALONE_APPLICATION=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    if(UNIX AND NOT APPLE)
        target_compile_definitions(DigivertTest PRIVATE JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XRENDER=0)
    endif()
    target_link_libraries(DigivertTest PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()
