set(patch_file "${CMAKE_CURRENT_LIST_DIR}/eon-platform-16x.patch")

execute_process(
    COMMAND git apply --reverse --check "${patch_file}"
    RESULT_VARIABLE already_applied
    OUTPUT_QUIET
    ERROR_QUIET)

if(already_applied EQUAL 0)
    message(STATUS "eon-platform 16x patch already applied")
    return()
endif()

execute_process(
    COMMAND git apply --whitespace=nowarn "${patch_file}"
    RESULT_VARIABLE apply_result)

if(NOT apply_result EQUAL 0)
    message(FATAL_ERROR "Failed to apply eon-platform 16x patch: ${patch_file}")
endif()

message(STATUS "eon-platform 16x patch applied")
