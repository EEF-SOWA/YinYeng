# Shared EON platform pin — the single source of truth for local builds and CI.
set(EON_PLATFORM_REF "v0.1.6-yinyeng2")

FetchContent_Declare(eon-platform
    GIT_REPOSITORY https://github.com/eefsowa-source/eon-platform.git
    GIT_TAG        ${EON_PLATFORM_REF}
    GIT_SHALLOW    TRUE
    PATCH_COMMAND  "${CMAKE_COMMAND}" -P
                   "${CMAKE_CURRENT_LIST_DIR}/patches/apply-eon-platform-16x.cmake")
FetchContent_MakeAvailable(eon-platform)
