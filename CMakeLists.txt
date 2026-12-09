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
    Tests/ParityTests.cpp)
target_include_directories(MultiFXTests PRIVATE Source)
target_compile_definitions(MultiFXTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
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
    target_compile_definitions(MultiFXTests PRIVATE MFX_RTSAN=1)
    target_compile_options(MultiFXTests PRIVATE -fsanitize=realtime -Wno-function-effects)
    target_link_options(MultiFXTests PRIVATE -fsanitize=realtime)
endif()

foreach(category Smoothing Filters Modulation Transposer Engine Parity)
    add_test(NAME ${category} COMMAND MultiFXTests ${category})
endforeach()

add_executable(MultiFXBenchmark Tests/Benchmark.cpp)
target_link_libraries(MultiFXBenchmark PRIVATE MultiFXDsp)
