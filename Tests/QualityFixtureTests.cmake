if(NOT DEFINED RENDERER OR NOT EXISTS "${RENDERER}")
    message(FATAL_ERROR "YinYeng quality renderer is missing: ${RENDERER}")
endif()
if(NOT DEFINED OUTPUT_DIR)
    message(FATAL_ERROR "OUTPUT_DIR is required")
endif()
# The --input WAV render below links the actual plugin, so it only exists in
# plugin builds. Pass -DPLUGIN_RENDERER=ON from those builds; DSP-only
# configurations exercise the fixture renders but cannot run this step.
if(NOT DEFINED PLUGIN_RENDERER)
    set(PLUGIN_RENDERER OFF)
endif()

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
foreach(fixture IN ITEMS vocal kick snare drumbus)
    set(output "${OUTPUT_DIR}/${fixture}.wav")
    execute_process(
        COMMAND "${RENDERER}"
                --output "${output}"
                --fixture "${fixture}"
                --sample-rate 48000
                --duration-samples 48000
                --block-pattern 64,127,256
                --yin 0.7
                --yang 0.5
                --mix 1.0
                --auto-gain true
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${fixture} render failed (${result}): ${stderr}")
    endif()
    file(SIZE "${output}" output_size)
    if(output_size LESS 1024)
        message(FATAL_ERROR "${fixture} render is unexpectedly small: ${output_size}")
    endif()
endforeach()

if(PLUGIN_RENDERER)
    execute_process(
        COMMAND "${RENDERER}"
                --output "${OUTPUT_DIR}/input-render.wav"
                --input "${OUTPUT_DIR}/vocal.wav"
                --block-pattern 64,127,256
                --yin 0.7
                --yang 0.5
                --mix 1.0
                --auto-gain false
                --quality 2
        RESULT_VARIABLE input_result
        ERROR_VARIABLE input_stderr
    )
    if(NOT input_result EQUAL 0)
        message(FATAL_ERROR "input-file render failed (${input_result}): ${input_stderr}")
    endif()
    file(SHA256 "${OUTPUT_DIR}/vocal.wav" input_hash)
    file(SHA256 "${OUTPUT_DIR}/input-render.wav" processed_hash)
    if(input_hash STREQUAL processed_hash)
        message(FATAL_ERROR "input-file render did not process the supplied audio")
    endif()
endif()

execute_process(
    COMMAND "${RENDERER}"
            --output "${OUTPUT_DIR}/two-tone.wav"
            --fixture two_tone
            --sample-rate 48000
            --duration-samples 16384
            --block-pattern 128
            --frequency-hz 18000
            --frequency2-hz 19000
            --amplitude 0.4
            --yin 1.0
            --yang 1.0
            --quality 2
    RESULT_VARIABLE two_tone_result
    ERROR_VARIABLE two_tone_stderr
)
if(NOT two_tone_result EQUAL 0)
    message(FATAL_ERROR "two-tone render failed (${two_tone_result}): ${two_tone_stderr}")
endif()

# Eco/High oversampling selection lives in the plugin quality paths; the
# DSP-only renderer intentionally has no quality parameter, so both renders
# would be identical by design. Compare hashes only for plugin renderers.
if(PLUGIN_RENDERER)
    foreach(quality IN ITEMS 0 2)
        set(output "${OUTPUT_DIR}/quality-${quality}.wav")
        execute_process(
            COMMAND "${RENDERER}"
                    --output "${output}"
                    --fixture sine
                    --sample-rate 48000
                    --duration-samples 16384
                    --block-pattern 128
                    --frequency-hz 14000
                    --amplitude 0.8
                    --yin 1.0
                    --yang 1.0
                    --mix 1.0
                    --auto-gain false
                    --quality "${quality}"
            RESULT_VARIABLE result
            ERROR_VARIABLE stderr
        )
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "quality ${quality} render failed (${result}): ${stderr}")
        endif()
    endforeach()
    file(SHA256 "${OUTPUT_DIR}/quality-0.wav" eco_hash)
    file(SHA256 "${OUTPUT_DIR}/quality-2.wav" high_hash)
    if(eco_hash STREQUAL high_hash)
        message(FATAL_ERROR "quality renderer ignored Eco/High oversampling selection")
    endif()
endif()
