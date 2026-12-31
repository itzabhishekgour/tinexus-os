# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)

# Read VERSION file
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TINEXUS_VERSION_RAW)
string(STRIP "${TINEXUS_VERSION_RAW}" TINEXUS_VERSION)

project(TinexusPlatform
    VERSION ${TINEXUS_VERSION}
    DESCRIPTION "Tinexus Wayland Desktop Platform"
    HOMEPAGE_URL "https://github.com/itzabhishekgour/tinexus-os"
    LANGUAGES C CXX
)

# Mandatory C++20 enforcement
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Unified output directories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Prevent in-source builds
if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR
        "In-source builds are strictly forbidden. "
        "Please create a build directory (e.g. build/debug) and run CMake from there."
    )
endif()

# Global Options
option(TINEXUS_ENABLE_SANITIZERS "Enable ASan/UBSan sanitizers in debug builds" OFF)
option(TINEXUS_WARNINGS_AS_ERRORS "Treat all compiler warnings as errors" OFF)
option(TINEXUS_ENABLE_LTO "Enable Link-Time Optimization in release builds" OFF)
option(BUILD_TESTING "Build unit and integration test suites" ON)
option(TINEXUS_BUILD_QT_APPS "Build Qt6-based desktop applications and test harness" OFF)

# Dynamically query wlroots package version to inject into compositor and UI string queries
find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    foreach(_wlr_pc IN ITEMS wlroots-0.19 wlroots-0.18 wlroots)
        pkg_check_modules(WLROOTS_GLOBAL QUIET ${_wlr_pc})
        if(WLROOTS_GLOBAL_FOUND AND WLROOTS_GLOBAL_VERSION)
            add_compile_definitions(TINEXUS_WLROOTS_VERSION="${WLROOTS_GLOBAL_VERSION}")
            break()
        endif()
    endforeach()
endif()
add_compile_definitions(TINEXUS_PLATFORM_VERSION="${TINEXUS_VERSION}")

# Strip builder filesystem paths from __FILE__, asserts, debug info, and sd-journal CODE_FILE
add_compile_definitions(SD_JOURNAL_SUPPRESS_LOCATION)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(
        "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=."
        "-ffile-prefix-map=${CMAKE_BINARY_DIR}=build"
        "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}=."
        "-fmacro-prefix-map=${CMAKE_BINARY_DIR}=build"
    )
endif()

# Interface target for warning flags
add_library(tinexus_warnings INTERFACE)
target_compile_options(tinexus_warnings INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Wcast-align
    -Wconversion
    -Wsign-conversion
    -Wnull-dereference
    -Wdouble-promotion
    -Wformat=2
    -Wimplicit-fallthrough
    -Wshadow
    -Wno-unused-parameter
    $<$<BOOL:${TINEXUS_WARNINGS_AS_ERRORS}>:-Werror>
)

# Interface target for sanitizers
add_library(tinexus_sanitizers INTERFACE)
if(TINEXUS_ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tinexus_sanitizers INTERFACE
        -fsanitize=address,undefined
        -fno-omit-frame-pointer
    )
    target_link_options(tinexus_sanitizers INTERFACE
        -fsanitize=address,undefined
    )
    if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
        target_compile_definitions(tinexus_sanitizers INTERFACE TINEXUS_CI_TEST_HOOKS=1)
    endif()
endif()

# Subdirectories according to monorepo layout in docs/COMPONENTS.md
if(BUILD_TESTING)
    enable_testing()
    # Centrally isolate every CTest executable in its own temp XDG/HOME/IPC/D-Bus sandbox.
    function(add_test)
        set(options)
        set(oneValueArgs NAME WORKING_DIRECTORY)
        set(multiValueArgs COMMAND CONFIGURATIONS)
        cmake_parse_arguments(T "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
        if(T_NAME AND T_COMMAND)
            list(GET T_COMMAND 0 _t_exe)
            list(REMOVE_AT T_COMMAND 0)
            if(TARGET "${_t_exe}")
                set(_t_exe "$<TARGET_FILE:${_t_exe}>")
            endif()
            set(_iso_args NAME "${T_NAME}" COMMAND "${CMAKE_SOURCE_DIR}/tests/run_isolated_test.sh" "${_t_exe}" ${T_COMMAND})
            if(T_WORKING_DIRECTORY)
                list(APPEND _iso_args WORKING_DIRECTORY "${T_WORKING_DIRECTORY}")
            endif()
            if(T_CONFIGURATIONS)
                list(APPEND _iso_args CONFIGURATIONS ${T_CONFIGURATIONS})
            endif()
            _add_test(${_iso_args})
        else()
            _add_test(${ARGN})
        endif()
    endfunction()
endif()

add_subdirectory(protocols)
add_subdirectory(src)
add_subdirectory(sdk)
add_subdirectory(tools)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
