if(NOT DEFINED VST3_BUNDLE OR VST3_BUNDLE STREQUAL "")
    message(FATAL_ERROR "VST3_BUNDLE was not provided")
endif()

set(manifest "${VST3_BUNDLE}/Contents/Resources/moduleinfo.json")
if(NOT EXISTS "${manifest}")
    message(FATAL_ERROR "VST3 manifest is missing: ${manifest}")
endif()

file(READ "${manifest}" manifest_contents)
if(manifest_contents STREQUAL "")
    message(FATAL_ERROR "VST3 manifest is empty: ${manifest}")
endif()

# Steinberg's moduleinfo format is JSON5 and intentionally contains trailing
# commas, so CMake's strict string(JSON ...) parser cannot validate it. Assert
# the schema fields that JUCE's helper must emit instead of accepting any
# arbitrary non-empty stale file.
if(NOT manifest_contents MATCHES "\"Name\"[ \t\r\n]*:[ \t\r\n]*\"YinYeng\"")
    message(FATAL_ERROR "VST3 manifest has the wrong plugin name: ${manifest}")
endif()
if(NOT manifest_contents MATCHES "\"Version\"[ \t\r\n]*:[ \t\r\n]*\"0\\.1\\.0\"")
    message(FATAL_ERROR "VST3 manifest has the wrong version: ${manifest}")
endif()
if(NOT manifest_contents MATCHES "\"Category\"[ \t\r\n]*:[ \t\r\n]*\"Audio Module Class\"")
    message(FATAL_ERROR "VST3 manifest has no audio module class: ${manifest}")
endif()

message(STATUS "VST3 manifest present: ${manifest}")

# A manifest written after the bundle was signed breaks the code signature
# seal, and hosts such as Live then refuse to load the plugin.
execute_process(COMMAND codesign --verify --deep --strict "${VST3_BUNDLE}"
    RESULT_VARIABLE seal_result
    ERROR_VARIABLE seal_error)
if(NOT seal_result EQUAL 0)
    message(FATAL_ERROR "VST3 bundle signature seal is invalid: ${seal_error}")
endif()
message(STATUS "VST3 bundle seal verified")
