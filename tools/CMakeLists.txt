# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexus-search-bench
    tinexus-search-bench.cpp
    ${CMAKE_SOURCE_DIR}/src/indexer/desktop_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/indexer/ram_snapshot.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/normalizer.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/intent_detector.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/cache.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/ranking_pipeline.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/provider_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/providers/app_provider.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/session.cpp
)

target_include_directories(tinexus-search-bench PRIVATE
    ${CMAKE_SOURCE_DIR}/src/indexer/include
    ${CMAKE_SOURCE_DIR}/src/searchd/include
)

target_link_libraries(tinexus-search-bench PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_subdirectory(tinexusctl)
add_subdirectory(tinexus-comp-inspector)

# Build standalone compositor test clients used by tools/run_session_lock_security_test.sh
# and tools/test_x11_e2e.sh (KI-024).
if(BUILD_TESTING)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(TINEXUS_WL_CLIENT QUIET IMPORTED_TARGET wayland-client)
        pkg_check_modules(TINEXUS_X11 QUIET IMPORTED_TARGET x11)
    endif()

    set(EXT_SESSION_LOCK_XML "/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")
    find_program(TOOLS_WAYLAND_SCANNER wayland-scanner)
    if(TINEXUS_WL_CLIENT_FOUND AND EXISTS "${EXT_SESSION_LOCK_XML}" AND TOOLS_WAYLAND_SCANNER)
        set(TOOLS_EXT_LOCK_C "${CMAKE_CURRENT_BINARY_DIR}/ext-session-lock-v1-client-protocol.c")
        set(TOOLS_EXT_LOCK_H "${CMAKE_CURRENT_BINARY_DIR}/ext-session-lock-v1-client-protocol.h")
        add_custom_command(
            OUTPUT "${TOOLS_EXT_LOCK_C}" "${TOOLS_EXT_LOCK_H}"
            COMMAND "${TOOLS_WAYLAND_SCANNER}" private-code "${EXT_SESSION_LOCK_XML}" "${TOOLS_EXT_LOCK_C}"
            COMMAND "${TOOLS_WAYLAND_SCANNER}" client-header "${EXT_SESSION_LOCK_XML}" "${TOOLS_EXT_LOCK_H}"
            DEPENDS "${EXT_SESSION_LOCK_XML}"
            VERBATIM
        )
        add_executable(test_session_lock_security
            test_session_lock_security.c
            ${TOOLS_EXT_LOCK_C}
        )
        target_include_directories(test_session_lock_security PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}
            ${CMAKE_BINARY_DIR}/protocols
        )
        target_link_libraries(test_session_lock_security PRIVATE
            tinexus_protocols_client
            PkgConfig::TINEXUS_WL_CLIENT
            tinexus_sanitizers
        )
        set_target_properties(test_session_lock_security PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        )
    endif()

    if(TINEXUS_X11_FOUND)
        add_executable(test_x11_client
            test_x11_client.c
        )
        target_link_libraries(test_x11_client PRIVATE
            PkgConfig::TINEXUS_X11
            tinexus_sanitizers
        )
        set_target_properties(test_x11_client PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        )
    endif()
endif()
