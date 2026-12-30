cmake_minimum_required(VERSION 3.22)

# Without this the binaries inherit the build machine's macOS (minos 15.0)
# and refuse to load on older systems. 11.0 is the first Apple-Silicon
# release; it must be set before project().
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(YinYeng VERSION 0.2.0 LANGUAGES C CXX)

# Local builds default to the host architecture. Universal 2 is opt-in for a
# distributable artifact. An explicit CMAKE_OSX_ARCHITECTURES value still wins.
option(YINYENG_UNIVERSAL_BUILD "Build a Universal 2 macOS binary (arm64 + x86_64)" OFF)

if(APPLE AND YINYENG_UNIVERSAL_BUILD AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# MSVC only accepts its own /W flags; -Wextra/-Wpedantic are a hard cl error.
if(MSVC)
    set(YINYENG_WARN_FLAGS /W3)
else()
    set(YINYENG_WARN_FLAGS -Wall -Wextra -Wpedantic)
endif()

option(YINYENG_BUILD_PLUGIN "Build JUCE plug-in targets" ON)
option(YINYENG_BUILD_TESTS "Build DSP tests" ON)
option(YINYENG_ENABLE_WDF "Enable the circuit-modelled YANG residual" ON)
option(YINYENG_ENABLE_LTO "Enable link-time optimisation on plugin builds" OFF)
option(YINYENG_BUILD_QUALITY_ADAPTER "Build the AQG offline renderer" ${YINYENG_BUILD_TESTS})

if(YINYENG_ENABLE_WDF)
    include(FetchContent)
    set(CHOWDSP_WDF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(CHOWDSP_WDF_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(chowdsp_wdf
        GIT_REPOSITORY https://github.com/Chowdhury-DSP/chowdsp_wdf.git
        GIT_TAG 43bcd295e8403de913f9966f4fd7ff9d17c9f1a5
    )
    FetchContent_MakeAvailable(chowdsp_wdf)
endif()

add_library(YinYengDSP STATIC
    Source/DSP/YinYengDSP.cpp
    Source/DSP/HarmonicEngine.cpp
    Source/DSP/AnalogEvenStage.cpp
    Source/DSP/LevelMatcher.cpp
    Source/DSP/YangCompressor.cpp
    Source/DSP/JilesAthertonTape.cpp
    Source/Presets/FactoryPresets.cpp
)
target_include_directories(YinYengDSP PUBLIC Source)
target_compile_features(YinYengDSP PUBLIC cxx_std_20)
target_compile_definitions(YinYengDSP PUBLIC $<$<CXX_COMPILER_ID:MSVC>:_USE_MATH_DEFINES>)
# Propagate /utf-8 PUBLICly so PluginEditor.cpp and tests linking YinYengDSP also get it on MSVC.
target_compile_options(YinYengDSP PUBLIC $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_compile_options(YinYengDSP PRIVATE ${YINYENG_WARN_FLAGS})

# Rust port of the DSP core (rust/). OFF by default so builds without cargo are
# unaffected; ON imports the yinyeng-dsp-ffi staticlib through Corrosion and
# exposes it with its C header as `yinyeng_dsp_rust`. Nothing ships it yet.
option(YINYENG_DSP_RUST "Build the Rust yinyeng-dsp-ffi staticlib (needs cargo)" OFF)
if(YINYENG_DSP_RUST)
    list(LENGTH CMAKE_OSX_ARCHITECTURES yinyeng_osx_arch_count)
    if(APPLE AND yinyeng_osx_arch_count GREATER 1)
        # Corrosion builds a single Rust target, so a universal build runs one
        # cargo build per arch and merges them with lipo.
        # shortcut: always the release Rust profile, add per-config targets if debug Rust is needed.
        find_program(YINYENG_CARGO cargo REQUIRED)
        set(yinyeng_rust_dir ${CMAKE_CURRENT_BINARY_DIR}/yinyeng-dsp-rust)
        set(yinyeng_rust_targets)
        set(yinyeng_rust_slices)
        foreach(arch IN LISTS CMAKE_OSX_ARCHITECTURES)
            string(REPLACE "arm64" "aarch64" triple "${arch}-apple-darwin")
            list(APPEND yinyeng_rust_targets --target ${triple})
            list(APPEND yinyeng_rust_slices ${yinyeng_rust_dir}/${triple}/release/libyinyeng_dsp_ffi.a)
        endforeach()
        set(yinyeng_rust_universal ${yinyeng_rust_dir}/libyinyeng_dsp_ffi.a)
        set(yinyeng_rust_env)
        if(CMAKE_OSX_DEPLOYMENT_TARGET)
            set(yinyeng_rust_env MACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET})
        endif()
        add_custom_target(yinyeng_dsp_ffi_cargo
            COMMAND ${CMAKE_COMMAND} -E env ${yinyeng_rust_env}
                    ${YINYENG_CARGO} build --release -p yinyeng-dsp-ffi ${yinyeng_rust_targets}
                    --manifest-path ${CMAKE_CURRENT_SOURCE_DIR}/rust/Cargo.toml
                    --target-dir ${yinyeng_rust_dir}
            # Copy only on change so an unchanged crate does not relink the consumer.
            COMMAND lipo -create ${yinyeng_rust_slices} -output ${yinyeng_rust_universal}.tmp
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${yinyeng_rust_universal}.tmp ${yinyeng_rust_universal}
            BYPRODUCTS ${yinyeng_rust_universal}
            VERBATIM)
        add_library(yinyeng_dsp_ffi STATIC IMPORTED GLOBAL)
        set_target_properties(yinyeng_dsp_ffi PROPERTIES IMPORTED_LOCATION ${yinyeng_rust_universal})
        add_dependencies(yinyeng_dsp_ffi yinyeng_dsp_ffi_cargo)
    else()
        include(FetchContent)
        FetchContent_Declare(Corrosion
            GIT_REPOSITORY https://github.com/corrosion-rs/corrosion.git
            GIT_TAG        v0.6.1
            GIT_SHALLOW    TRUE)
        FetchContent_MakeAvailable(Corrosion)
        corrosion_import_crate(MANIFEST_PATH ${CMAKE_CURRENT_SOURCE_DIR}/rust/Cargo.toml
                               CRATES yinyeng-dsp-ffi)
    endif()
    add_library(yinyeng_dsp_rust INTERFACE)
    target_include_directories(yinyeng_dsp_rust INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/rust/yinyeng-dsp-ffi/include)
    target_link_libraries(yinyeng_dsp_rust INTERFACE yinyeng_dsp_ffi)
endif()

# Shared framework-free DSP core, pinned via cmake/Platform.cmake and fetched
# at configure time; eon-platform is the single source of truth.
include(FetchContent)
include(cmake/Platform.cmake)
message(STATUS "eon-platform pinned at ${EON_PLATFORM_REF}")
target_link_libraries(YinYengDSP PUBLIC eon_dsp)
target_compile_definitions(YinYengDSP PUBLIC YINYENG_HAVE_EON_DSP=1)

if(YINYENG_ENABLE_WDF)
    target_link_libraries(YinYengDSP PUBLIC chowdsp::chowdsp_wdf)
    target_compile_definitions(YinYengDSP PUBLIC YINYENG_ENABLE_WDF=1)
else()
    target_compile_definitions(YinYengDSP PUBLIC YINYENG_ENABLE_WDF=0)
endif()

if(YINYENG_BUILD_QUALITY_ADAPTER)
    add_executable(YinYengQualityRender
        quality/adapter/YinYengQualityRender.cpp
    )
    if(NOT YINYENG_BUILD_PLUGIN)
        target_link_libraries(YinYengQualityRender PRIVATE YinYengDSP)
    endif()
    target_compile_features(YinYengQualityRender PRIVATE cxx_std_20)
    target_compile_options(YinYengQualityRender PRIVATE ${YINYENG_WARN_FLAGS})
endif()

if(YINYENG_BUILD_TESTS)
    enable_testing()
    if(TARGET YinYengQualityRender)
        add_test(NAME YinYengQualityFixtureTests
                COMMAND ${CMAKE_COMMAND}
                        "-DRENDERER=$<TARGET_FILE:YinYengQualityRender>"
                        "-DOUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/quality-fixtures-ctest"
                        "-DPLUGIN_RENDERER=${YINYENG_BUILD_PLUGIN}"
                        -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/QualityFixtureTests.cmake")
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        if(YINYENG_BUILD_PLUGIN)
            add_test(NAME YinYengQualityOrdering
                    COMMAND "${Python3_EXECUTABLE}"
                            "${CMAKE_CURRENT_SOURCE_DIR}/quality/quality_order.py"
                            "--renderer=$<TARGET_FILE:YinYengQualityRender>")
        endif()
    endif()
    add_executable(YinYengDSPTests Tests/DSPTests.cpp)
    target_link_libraries(YinYengDSPTests PRIVATE YinYengDSP)
    target_compile_options(YinYengDSPTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengDSPTests COMMAND YinYengDSPTests)

    add_executable(YinYengParityGateTests Tests/ParityGateTests.cpp)
    target_link_libraries(YinYengParityGateTests PRIVATE YinYengDSP)
    target_compile_options(YinYengParityGateTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengParityGateTests COMMAND YinYengParityGateTests)

    add_executable(YinYengJilesAthertonTapeTests Tests/JilesAthertonTapeTests.cpp)
    target_link_libraries(YinYengJilesAthertonTapeTests PRIVATE YinYengDSP)
    target_compile_options(YinYengJilesAthertonTapeTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengJilesAthertonTapeTests COMMAND YinYengJilesAthertonTapeTests)

    add_executable(YinYengYangCompressorTests Tests/YangCompressorTests.cpp)
    target_link_libraries(YinYengYangCompressorTests PRIVATE YinYengDSP)
    target_compile_options(YinYengYangCompressorTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengYangCompressorTests COMMAND YinYengYangCompressorTests)

    add_executable(YinYengLevelMatcherTests Tests/LevelMatcherTests.cpp)
    target_link_libraries(YinYengLevelMatcherTests PRIVATE YinYengDSP)
    target_compile_options(YinYengLevelMatcherTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengLevelMatcherTests COMMAND YinYengLevelMatcherTests)

    if(YINYENG_DSP_RUST)
        # Bit parity of the Rust C ABI against the C++ classes, in one process. The test
        # compiles its own copy of the C++ sources without fused multiply-adds (Rust never
        # fuses), so the reference has the same rounding; the shipped YinYengDSP keeps its codegen.
        add_executable(YinYengRustParityTests Tests/RustParityTests.cpp
            Source/DSP/LevelMatcher.cpp Source/DSP/JilesAthertonTape.cpp
            Source/DSP/YangCompressor.cpp)
        target_include_directories(YinYengRustParityTests PRIVATE Source)
        target_compile_features(YinYengRustParityTests PRIVATE cxx_std_20)
        target_compile_definitions(YinYengRustParityTests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:_USE_MATH_DEFINES>)
        target_link_libraries(YinYengRustParityTests PRIVATE yinyeng_dsp_rust)
        target_compile_options(YinYengRustParityTests PRIVATE ${YINYENG_WARN_FLAGS}
            $<$<CXX_COMPILER_ID:MSVC>:/utf-8>
            $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-ffp-contract=off>)
        add_test(NAME YinYengRustParityTests COMMAND YinYengRustParityTests)
    endif()

    add_executable(YinYengFactoryPresetTests Tests/FactoryPresetTests.cpp)
    target_link_libraries(YinYengFactoryPresetTests PRIVATE YinYengDSP)
    target_compile_options(YinYengFactoryPresetTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengFactoryPresetTests COMMAND YinYengFactoryPresetTests)

    add_executable(YinYengPresetRenderTests Tests/PresetRenderTests.cpp)
    target_link_libraries(YinYengPresetRenderTests PRIVATE YinYengDSP)
    target_compile_options(YinYengPresetRenderTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengPresetRenderTests COMMAND YinYengPresetRenderTests)

    # Compile gate plus numerical contract for the vendored shared DSP core.
    add_executable(YinYengEonCoreTests Tests/EonCoreTests.cpp)
    target_link_libraries(YinYengEonCoreTests PRIVATE YinYengDSP)
    target_compile_options(YinYengEonCoreTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengEonCoreTests COMMAND YinYengEonCoreTests)
endif()

if(YINYENG_BUILD_PLUGIN)
    if(DEFINED ENV{JUCE_DIR})
        set(JUCE_ROOT "$ENV{JUCE_DIR}")
    endif()

    if(JUCE_ROOT)
        add_subdirectory("${JUCE_ROOT}" juce)
    else()
        # Tarball beats a git clone on cold CI runners; hash pins the source.
        include(FetchContent)
        FetchContent_Declare(JUCE
            URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.17-security.tar.gz
            URL_HASH SHA256=d37bab9f2330c50f42ba979575f6b55d5d3b23fa94221c2e57cac3abb69ac6d9
        )
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_plugin(YinYeng
        COMPANY_NAME "EON Audio"
        COMPANY_WEBSITE "https://eonaudio.systems"
        COMPANY_EMAIL "dev@eonaudio.systems"
        COMPANY_COPYRIGHT "Copyright (c) 2026 EON Audio"
        PLUGIN_MANUFACTURER_CODE Eons
        PLUGIN_CODE Yy01
        FORMATS VST3 AU Standalone
        PRODUCT_NAME "YinYeng"
        BUNDLE_ID com.eonaudio.yinyeng
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        # Keep JUCE's moduleinfo.json generation enabled for VST3 fast scans.
        # The JUCE helper's remove command is not shell-safe when the build
        # directory itself contains '&', so Release format builds use an
        # ampersand-free out-of-tree binary directory (see TEST_REPORT.md).
        VST3_AUTO_MANIFEST TRUE
    )
    juce_generate_juce_header(YinYeng)
    target_sources(YinYeng PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/UI/EditorDrawing.cpp
        Source/UI/EditorLayout.cpp
        Source/UI/HarmonicPreview.cpp
        Source/UI/LookAndFeel.cpp
        Source/UI/Meter.cpp
        Source/UI/Palette.cpp
        Source/UI/PresetBrowser.cpp
    )
    target_include_directories(YinYeng PRIVATE Source)
    juce_add_binary_data(YinYengFonts HEADER_NAME YinYengFonts.h NAMESPACE YinYengFonts SOURCES
        Source/UI/Fonts/Barlow-Medium.ttf
        Source/UI/Fonts/Barlow-SemiBold.ttf
        Source/UI/Fonts/ShipporiMincho-SemiBold.ttf
    )
    target_link_libraries(YinYeng PRIVATE YinYengFonts)
    # PluginProcessor.h exposes YinYengDSP types, so consumers such as the
    # editor/plugin contract tests also need its transitive include contract.
    target_link_libraries(YinYeng PUBLIC YinYengDSP)
    target_link_libraries(YinYeng PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_processors
        juce::juce_audio_plugin_client
        # The Standalone wrapper includes juce_audio_utils; removing it breaks that format.
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_dsp
        juce::juce_gui_basics
    )
    target_link_libraries(YinYeng PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    # Packaging turns this on; local builds and tests stay without LTO.
    if(YINYENG_ENABLE_LTO)
        # The DSP library holds the per-sample calls; without it LTO could not inline across its files.
        target_link_libraries(YinYengDSP PRIVATE juce::juce_recommended_lto_flags)
        target_link_libraries(YinYeng PRIVATE juce::juce_recommended_lto_flags)
        foreach(yinyeng_format_target YinYeng_VST3 YinYeng_AU YinYeng_Standalone)
            if(TARGET ${yinyeng_format_target})
                target_link_libraries(${yinyeng_format_target} PRIVATE juce::juce_recommended_lto_flags)
            endif()
        endforeach()
    endif()
    target_compile_definitions(YinYeng PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    # JUCE 8 ships VST2 inside juce_audio_plugin_client; this new plugin
    # has no released VST2 version, so the VST2/VST3 parameter-ID automation
    # conflict guard is silenced for the VST3 build.
    target_compile_definitions(YinYeng PRIVATE
        JUCE_IGNORE_VST3_MISMATCHED_PARAMETER_ID_WARNING=1)

    function(yinyeng_configure_plugin_consumer target)
        # Reuse JUCE objects already compiled into YinYeng instead of recompiling modules per target.
        target_link_libraries(${target} PRIVATE YinYeng)
        target_include_directories(${target} PRIVATE
            Source
            ${CMAKE_CURRENT_BINARY_DIR}/YinYeng_artefacts/JuceLibraryCode
            $<TARGET_PROPERTY:YinYeng,INCLUDE_DIRECTORIES>
        )
        target_compile_definitions(${target} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    endfunction()

    if(TARGET YinYengQualityRender)
        yinyeng_configure_plugin_consumer(YinYengQualityRender)
        target_compile_definitions(YinYengQualityRender PRIVATE YINYENG_RENDER_PLUGIN=1)
    endif()

    if(APPLE AND TARGET YinYeng_VST3)
        get_target_property(YINYENG_VST3_BUNDLE YinYeng_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
    endif()

    if(YINYENG_BUILD_TESTS)
        add_executable(YinYengPluginTests Tests/PluginTests.cpp Tests/support/AllocationGuard.cpp)
        yinyeng_configure_plugin_consumer(YinYengPluginTests)
        target_compile_options(YinYengPluginTests PRIVATE ${YINYENG_WARN_FLAGS})
        add_test(NAME YinYengPluginTests COMMAND YinYengPluginTests)

        add_executable(YinYengUIShot Tests/UIShot.cpp)
        add_executable(YinYengEditorContractTests Tests/EditorContractTests.cpp)
        yinyeng_configure_plugin_consumer(YinYengEditorContractTests)
        add_test(NAME YinYengEditorContractTests COMMAND YinYengEditorContractTests)

        yinyeng_configure_plugin_consumer(YinYengUIShot)
        add_test(NAME YinYengUIShot
                 COMMAND YinYengUIShot "${CMAKE_CURRENT_BINARY_DIR}/uishots-ctest")

        if(APPLE AND YINYENG_VST3_BUNDLE)
            add_test(NAME YinYengVST3Manifest
                     COMMAND ${CMAKE_COMMAND}
                             "-DVST3_BUNDLE=${YINYENG_VST3_BUNDLE}"
                             "-DEXPECTED_VERSION=${PROJECT_VERSION}"
                             -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/VerifyVST3Manifest.cmake")
        endif()
    endif()

    if(APPLE)
        set_target_properties(YinYeng PROPERTIES
            XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
            XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Manual"
        )
    endif()
endif()
