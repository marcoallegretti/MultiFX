cmake_minimum_required(VERSION 3.22)

project(MultiFX VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

option(MFX_RTSAN "Build the tests with Clang RealtimeSanitizer checking the nonblocking audio entry points" OFF)

if(MSVC)
    add_compile_options(/permissive- /W4 /wd4458)
else()
    add_compile_options(-Wall -Wextra -ffp-contract=off)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    URL https://codeload.github.com/juce-framework/JUCE/tar.gz/dabd5ad13cd869cba41046947fffc8e5ce5cd662
    URL_HASH SHA256=302949ee39f8fce798ee2bbd30445f8f31a4ecf4643463c68c54882020e16c13
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
FetchContent_MakeAvailable(JUCE)

add_library(mfx_exact_float_comparison INTERFACE)
if(NOT MSVC)
    target_compile_options(mfx_exact_float_comparison INTERFACE -Wno-float-equal)
endif()

add_library(MultiFXDsp STATIC Source/dsp/Engine.cpp)
target_include_directories(MultiFXDsp PUBLIC Source)
target_link_libraries(MultiFXDsp PRIVATE juce::juce_recommended_warning_flags mfx_exact_float_comparison)
set_target_properties(MultiFXDsp PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

if(DEFINED ENV{CI})
    set(MFX_INSTALL_DEFAULT OFF)
else()
    set(MFX_INSTALL_DEFAULT ON)
endif()
option(MFX_INSTALL_AFTER_BUILD "Copy the built plug-in into the user plug-in folders" ${MFX_INSTALL_DEFAULT})

set(MFX_FORMATS VST3)
if(APPLE)
    list(APPEND MFX_FORMATS AU)
endif()

set(MFX_COPY_ARGUMENTS)
if(MFX_INSTALL_AFTER_BUILD AND WIN32)
    list(APPEND MFX_COPY_ARGUMENTS VST3_COPY_DIR "$ENV{LOCALAPPDATA}/Programs/Common/VST3")
endif()

juce_add_plugin(MultiFX
    PRODUCT_NAME "MultiFX"
    VERSION "${PROJECT_VERSION}"
    COMPANY_NAME "Ivan de Carolis"
    COMPANY_COPYRIGHT "2026, Ivan de Carolis"
    DESCRIPTION "Multi-effect"
    BUNDLE_ID "com.ivandecarolis.multifx"
    PLUGIN_MANUFACTURER_CODE IvdC
    PLUGIN_CODE Mfx1
    FORMATS ${MFX_FORMATS}
    VST3_CATEGORIES Fx
    AU_MAIN_TYPE kAudioUnitType_Effect
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${MFX_INSTALL_AFTER_BUILD}
    ${MFX_COPY_ARGUMENTS})

set(MFX_PLUGIN_SOURCES
    Source/plugin/Parameters.cpp
    Source/plugin/PluginProcessor.cpp
    Source/plugin/PluginEditor.cpp
    Source/plugin/gui/Controls.cpp
    Source/plugin/gui/Theme.cpp)

set(MFX_PLUGIN_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_sources(MultiFX PRIVATE ${MFX_PLUGIN_SOURCES})
target_include_directories(MultiFX PRIVATE Source)
target_compile_definitions(MultiFX PUBLIC ${MFX_PLUGIN_DEFINITIONS})
target_link_libraries(MultiFX
    PRIVATE
        MultiFXDsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
        mfx_exact_float_comparison)

enable_testing()

juce_add_console_app(MultiFXTests PRODUCT_NAME "MultiFXTests")
target_sources(MultiFXTests PRIVATE
    Tests/Main.cpp
    Tests/Signals.cpp
    Tests/AllocationCounter.cpp
    Tests/SmoothingTests.cpp
    Tests/FilterTests.cpp
    Tests/ModulationTests.cpp
    Tests/TransposerTests.cpp
    Tests/EngineTests.cpp
    Tests/ParityScenarios.cpp
    Tests/ParityTests.cpp
    Tests/ProcessorTests.cpp
    Tests/HostingTests.cpp
    Tests/EditorTests.cpp)
target_sources(MultiFXTests PRIVATE ${MFX_PLUGIN_SOURCES})
target_include_directories(MultiFXTests PRIVATE Source)
target_compile_definitions(MultiFXTests PRIVATE ${MFX_PLUGIN_DEFINITIONS} JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_PLUGINHOST_VST3=1
    MFX_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/Tests/Data")
target_link_libraries(MultiFXTests
    PRIVATE
        MultiFXDsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
        mfx_exact_float_comparison)

if(MFX_RTSAN)
    add_executable(MultiFXRealtimeProbe Tests/RealtimeProbe.cpp)
    foreach(target MultiFXTests MultiFXRealtimeProbe)
        target_compile_definitions(${target} PRIVATE MFX_RTSAN=1)
        target_compile_options(${target} PRIVATE -fsanitize=realtime -Wno-function-effects)
        target_link_options(${target} PRIVATE -fsanitize=realtime)
    endforeach()
endif()

foreach(category Smoothing Filters Modulation Transposer Engine Parity Processor Editor)
    add_test(NAME ${category} COMMAND MultiFXTests ${category})
endforeach()
add_dependencies(MultiFXTests MultiFX_VST3)
add_test(NAME Hosting COMMAND MultiFXTests Hosting)
set_tests_properties(Hosting PROPERTIES ENVIRONMENT "MFX_VST3=$<GENEX_EVAL:$<TARGET_PROPERTY:MultiFX_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

add_executable(MultiFXBenchmark Tests/Benchmark.cpp)
target_link_libraries(MultiFXBenchmark PRIVATE MultiFXDsp)
