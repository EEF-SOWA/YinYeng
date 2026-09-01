cmake_minimum_required(VERSION 3.22)

project(YinYeng VERSION 0.1.0 LANGUAGES C CXX)

# Keep native overrides possible, but make macOS release builds loadable by
# both Apple-Silicon and Rosetta Ableton Live by default.  An explicitly
# supplied -DCMAKE_OSX_ARCHITECTURES=... always wins.
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING
        "macOS architectures (Universal 2 by default)" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(YINYENG_BUILD_PLUGIN "Build JUCE plug-in targets" ON)
option(YINYENG_BUILD_TESTS "Build DSP tests" ON)

add_library(YinYengDSP STATIC
    Source/DSP/YinYengDSP.cpp
)
target_include_directories(YinYengDSP PUBLIC Source)
target_compile_features(YinYengDSP PUBLIC cxx_std_20)
target_compile_options(YinYengDSP PRIVATE -Wall -Wextra -Wpedantic)

if(YINYENG_BUILD_TESTS)
    enable_testing()
    add_executable(YinYengDSPTests Tests/DSPTests.cpp)
    target_link_libraries(YinYengDSPTests PRIVATE YinYengDSP)
    target_compile_options(YinYengDSPTests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME YinYengDSPTests COMMAND YinYengDSPTests)
endif()

if(YINYENG_BUILD_PLUGIN)
    if(DEFINED ENV{JUCE_DIR})
        set(JUCE_ROOT "$ENV{JUCE_DIR}")
    elseif(EXISTS "/Users/sungha/JUCE")
        set(JUCE_ROOT "/Users/sungha/JUCE")
    endif()

    if(JUCE_ROOT)
        add_subdirectory("${JUCE_ROOT}" juce)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.14
        )
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_plugin(YinYeng
        COMPANY_NAME "EON Audio Systems"
        COMPANY_WEBSITE "https://eonaudio.systems"
        COMPANY_EMAIL "dev@eonaudio.systems"
        PLUGIN_MANUFACTURER_CODE Eons
        PLUGIN_CODE Yy01
        FORMATS VST3 AU Standalone
        PRODUCT_NAME "YinYeng"
        BUNDLE_ID com.eonaudio.yinyeng
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        # Keep the Steinberg moduleinfo.json in the built VST3 bundle.  The
        # JUCE helper's post-build shell step is safe when configured from an
        # ampersand-free out-of-tree path (the source checkout itself contains
        # an ampersand), which is the release verification path documented in
        # TEST_REPORT.md.
        VST3_AUTO_MANIFEST TRUE
    )
    juce_generate_juce_header(YinYeng)
    target_sources(YinYeng PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
    )
    target_include_directories(YinYeng PRIVATE Source)
    target_link_libraries(YinYeng PRIVATE
        YinYengDSP
        juce::juce_audio_basics
        juce::juce_audio_processors
        juce::juce_audio_plugin_client
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_dsp
        juce::juce_gui_basics
    )
    target_compile_definitions(YinYeng PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    # JUCE 8.0.14 ships VST2 inside juce_audio_plugin_client; this new plugin
    # has no released VST2 version, so the VST2/VST3 parameter-ID automation
    # conflict guard is silenced for the VST3 build.
    target_compile_definitions(YinYeng PRIVATE
        JUCE_IGNORE_VST3_MISMATCHED_PARAMETER_ID_WARNING=1)

    if(YINYENG_BUILD_TESTS)
        add_executable(YinYengPluginTests Tests/PluginTests.cpp)
        target_link_libraries(YinYengPluginTests PRIVATE
            YinYeng
            juce::juce_audio_processors
            juce::juce_dsp
        )
        target_compile_definitions(YinYengPluginTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
        target_compile_options(YinYengPluginTests PRIVATE -Wall -Wextra -Wpedantic)
        add_test(NAME YinYengPluginTests COMMAND YinYengPluginTests)

        add_executable(YinYengUIShot Tests/UIShot.cpp)
        target_link_libraries(YinYengUIShot PRIVATE
            YinYeng
            juce::juce_audio_processors
            juce::juce_gui_basics
            juce::juce_graphics
        )
        target_compile_definitions(YinYengUIShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    endif()

    if(APPLE)
        set_target_properties(YinYeng PROPERTIES
            XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
            XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Manual"
        )
    endif()
endif()
