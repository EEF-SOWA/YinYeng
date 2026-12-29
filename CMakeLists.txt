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

# YANG WDF circuit blend, exposed so a tuning sweep can be built without a
# source edit. 0.35 is the shipped value; changing it changes YANG's harmonic
# character and must be re-measured with quality/shaper_probe.py.
set(YINYENG_CIRCUIT_BLEND "0.35" CACHE STRING "YANG WDF circuit blend (0..1)")
# No f suffix: the sources static_cast the value, and a literal "0f" or "1f"
# lexes as a malformed octal constant.
target_compile_definitions(YinYengDSP PUBLIC YINYENG_CIRCUIT_BLEND=${YINYENG_CIRCUIT_BLEND})

# Triode residual trim, exposed so the biased push-pull stage can be isolated
# from the analytic polynomial residual during diagnosis. 0.55 is the shipped
# value; changing it changes YIN's harmonic balance.
set(YINYENG_TRIODE_TRIM "0.55" CACHE STRING "Triode residual trim (0 = polynomial residual only)")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_TRIODE_TRIM=${YINYENG_TRIODE_TRIM})

# Level-tracking harmonic density, exposed so a tuning sweep can be built
# without a source edit. 0 keeps the original clamped weight; higher values let
# harmonic density keep rising once the old clamp saturated. Changing it changes
# how the unit responds to drive and must be re-measured with
# quality/reference/manifests/yinyeng_engine_curve.json.
set(YINYENG_LEVEL_DENSITY "1.5" CACHE STRING "Level-tracking harmonic density depth (0 = original clamp)")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_LEVEL_DENSITY=${YINYENG_LEVEL_DENSITY})

# Exponent on the level-tracking density shape. 0.5 is the shipped square root.
# The drive-law slope rises monotonically with this exponent but only weakly: at
# depth 1.5 the measured balanced-path slope moves 0.53 (0.5) -> 0.68 (1.0) ->
# 0.78 (1.5). The drive tanh saturation, not this weight, sets most of the
# slope. Exposed so the response shape can be swept without a source edit;
# re-measure with docs/validation/2026-09-30-density-exponent/ before changing
# the ship value.
set(YINYENG_DENSITY_EXP "0.5" CACHE STRING "Level-tracking density law exponent (0.5 = shipped square root)")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_DENSITY_EXP=${YINYENG_DENSITY_EXP})

# Level-tracking drive density. The slope measurements identified the drive
# tanh saturation - not the post-shaper density weight - as the mechanism that
# sets most of the drive-law slope, so past the same density-clamp point this
# depth also scales the drive-stage argument itself (odd/even/circuit tanh
# inputs by 1 + k*densityShape), pushing the saturator deeper as the source
# gets hotter. 0 is the shipped fixed drive: the gain is then exactly 1.0f and
# the default build renders bit-identical output. Exposed so the structural
# lever can be swept without a source edit; re-measure with
# docs/validation/2026-09-30-drive-density/ before changing the ship value.
set(YINYENG_DRIVE_DENSITY "0" CACHE STRING "Level-tracking drive amplitude depth (0 = shipped fixed drive)")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_DRIVE_DENSITY=${YINYENG_DRIVE_DENSITY})

# Whether the drive-density depth also reaches the YANG branch. 1 (the default
# experiment shape) applies it to the YIN drive only, so the odd-side slope can
# be swept without deepening the even stage into the symmetric-clipping region
# where its second harmonic collapses. That collapse is the even residual's own
# saturation limit, measured separately in
# docs/validation/2026-09-29-even-path-decline/, and applying the depth to both
# drives only moves it earlier: on the 2026-09-29 slope metric k=1.0 drops the
# even slope to 0.085 against the shipped 0.385. 0 applies it to both drives.
set(YINYENG_DRIVE_DENSITY_EVEN "1" CACHE STRING "Drive density reach (1 = YIN drive only, 0 = both drives)")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_DRIVE_DENSITY_EVEN=${YINYENG_DRIVE_DENSITY_EVEN})

# YIN fundamental compensation, exposed so the level-neutrality change can be
# measured against the previous behaviour without a source edit. 1.0 subtracts
# the estimated fundamental of the whole odd branch (polynomial + triode);
# 0 restores the loudness-coupled macro. Changes H1 vs yin and must be
# re-measured with quality/reference/manifests/yinyeng_macros.json.
set(YINYENG_FUND_COMP "1.0" CACHE STRING "YIN fundamental compensation depth (0 = off)")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_FUND_COMP=${YINYENG_FUND_COMP})

# Calibration scale on the compensation estimate; centres the residual
# error of the RMS-based fundamental estimate across the level range.
set(YINYENG_COMP_SCALE "0.95" CACHE STRING "YIN fundamental compensation calibration scale")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_COMP_SCALE=${YINYENG_COMP_SCALE})

# Exponent on the high-level compensation taper: taperArg^p keeps enough
# compensation at hot input to pin the fundamental without touching the
# -18 dBFS reference band.
set(YINYENG_COMP_TAPER "1.1" CACHE STRING "YIN fundamental compensation taper exponent")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_COMP_TAPER=${YINYENG_COMP_TAPER})

# Odd residual topology experiment. 0 ships the measured tanh->polynomial
# order; 1 saturates after the polynomial, removing the +19 dB H3
# interference null at the cost of direct (non-ADAA) evaluation.
set(YINYENG_ODD_TOPOLOGY "0" CACHE STRING "Odd residual topology (0 = tanh then poly, 1 = poly then tanh)")
target_compile_definitions(YinYengDSP PUBLIC YINYENG_ODD_TOPOLOGY=${YINYENG_ODD_TOPOLOGY})

# Reject unsupported build-time voicings instead of silently clipping them in
# the DSP or accepting a value that only fails when the C++ target compiles.
function(yinyeng_check_tuning_range name minimum maximum)
    if(NOT "${${name}}" MATCHES "^(0|[1-9][0-9]*)(\\.[0-9]+)?([eE][+-]?[0-9]+)?$")
        message(FATAL_ERROR "${name} must be a number in [${minimum}, ${maximum}]")
    endif()
    if(${name} LESS minimum OR ${name} GREATER maximum)
        message(FATAL_ERROR "${name}=${${name}} is outside [${minimum}, ${maximum}]")
    endif()
endfunction()

yinyeng_check_tuning_range(YINYENG_CIRCUIT_BLEND 0 1)
yinyeng_check_tuning_range(YINYENG_LEVEL_DENSITY 0 1.5)
yinyeng_check_tuning_range(YINYENG_DENSITY_EXP 0.25 1.5)
yinyeng_check_tuning_range(YINYENG_DRIVE_DENSITY 0 1.5)
yinyeng_check_tuning_range(YINYENG_FUND_COMP 0 1)
yinyeng_check_tuning_range(YINYENG_TRIODE_TRIM 0 1.5)
yinyeng_check_tuning_range(YINYENG_COMP_SCALE 0 2)
yinyeng_check_tuning_range(YINYENG_COMP_TAPER 0 4)
if(NOT YINYENG_DRIVE_DENSITY_EVEN MATCHES "^[01]$")
    message(FATAL_ERROR "YINYENG_DRIVE_DENSITY_EVEN must be 0 or 1")
endif()
if(NOT YINYENG_ODD_TOPOLOGY MATCHES "^[01]$")
    message(FATAL_ERROR "YINYENG_ODD_TOPOLOGY must be 0 or 1")
endif()
message(STATUS "YANG circuit blend: ${YINYENG_CIRCUIT_BLEND}")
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

    add_executable(YinYengOddOrderShaperTests Tests/OddOrderShaperTests.cpp Source/DSP/OddOrderShaper.cpp)
    target_link_libraries(YinYengOddOrderShaperTests PRIVATE YinYengDSP)
    target_compile_options(YinYengOddOrderShaperTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengOddOrderShaperTests COMMAND YinYengOddOrderShaperTests)

    add_executable(YinYengKorenPushPullTests Tests/KorenPushPullTests.cpp Source/DSP/KorenPushPull.cpp)
    target_link_libraries(YinYengKorenPushPullTests PRIVATE YinYengDSP)
    target_compile_options(YinYengKorenPushPullTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengKorenPushPullTests COMMAND YinYengKorenPushPullTests)

    add_executable(YinYengLevelMatcherTests Tests/LevelMatcherTests.cpp)
    target_link_libraries(YinYengLevelMatcherTests PRIVATE YinYengDSP)
    target_compile_options(YinYengLevelMatcherTests PRIVATE ${YINYENG_WARN_FLAGS})
    add_test(NAME YinYengLevelMatcherTests COMMAND YinYengLevelMatcherTests)

    if(YINYENG_DSP_RUST)
        # Bit parity of the Rust C ABI against the C++ classes, in one process. The test
        # compiles its own copy of the C++ sources without fused multiply-adds (Rust never
        # fuses), so the reference has the same rounding; the shipped YinYengDSP keeps its codegen.
        add_executable(YinYengRustParityTests Tests/RustParityTests.cpp
            Source/DSP/LevelMatcher.cpp Source/DSP/OddOrderShaper.cpp Source/DSP/JilesAthertonTape.cpp
            Source/DSP/YangCompressor.cpp)
        target_include_directories(YinYengRustParityTests PRIVATE Source)
        target_compile_features(YinYengRustParityTests PRIVATE cxx_std_20)
        target_link_libraries(YinYengRustParityTests PRIVATE yinyeng_dsp_rust)
        target_compile_options(YinYengRustParityTests PRIVATE ${YINYENG_WARN_FLAGS}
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
        Source/UI/KnobRaster.cpp
        Source/UI/LookAndFeel.cpp
        Source/UI/Meter.cpp
        Source/UI/Palette.cpp
        Source/UI/PresetBrowser.cpp
        Source/UI/VectorDrawing.cpp
    )
    target_include_directories(YinYeng PRIVATE Source)
    juce_add_binary_data(YinYengFonts HEADER_NAME YinYengFonts.h NAMESPACE YinYengFonts SOURCES
        Source/UI/Fonts/ShipporiMincho-Regular.ttf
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
