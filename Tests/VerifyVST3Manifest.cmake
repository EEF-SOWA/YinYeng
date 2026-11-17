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
string(REPLACE "." "\\." expected_version_regex "${EXPECTED_VERSION}")
if(EXPECTED_VERSION STREQUAL ""
   OR NOT manifest_contents MATCHES "\"Version\"[ \t\r\n]*:[ \t\r\n]*\"${expected_version_regex}\"")
    message(FATAL_ERROR "VST3 manifest has the wrong version: ${manifest}")
endif()
if(NOT manifest_contents MATCHES "\"Category\"[ \t\r\n]*:[ \t\r\n]*\"Audio Module Class\"")
    message(FATAL_ERROR "VST3 manifest has no audio module class: ${manifest}")
endif()

message(STATUS "VST3 manifest present: ${manifest}")
