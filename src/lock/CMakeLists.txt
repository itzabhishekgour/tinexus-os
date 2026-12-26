# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Quick
    Qml
    WaylandClient
    DBus
    Network
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

find_package(LayerShellQt QUIET)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)

set(EXT_SESSION_LOCK_XML "/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")
find_program(WAYLAND_SCANNER_EXEC wayland-scanner)
if(EXISTS "${EXT_SESSION_LOCK_XML}" AND WAYLAND_SCANNER_EXEC)
    set(EXT_LOCK_GEN_C "${CMAKE_CURRENT_BINARY_DIR}/ext-session-lock-v1-client-protocol.c")
    set(EXT_LOCK_GEN_H "${CMAKE_CURRENT_BINARY_DIR}/ext-session-lock-v1-client-protocol.h")
    add_custom_command(
        OUTPUT "${EXT_LOCK_GEN_C}" "${EXT_LOCK_GEN_H}"
        COMMAND "${WAYLAND_SCANNER_EXEC}" private-code "${EXT_SESSION_LOCK_XML}" "${EXT_LOCK_GEN_C}"
        COMMAND "${WAYLAND_SCANNER_EXEC}" client-header "${EXT_SESSION_LOCK_XML}" "${EXT_LOCK_GEN_H}"
        DEPENDS "${EXT_SESSION_LOCK_XML}"
        VERBATIM
    )
    set(EXT_LOCK_PROTO_SRC "${EXT_LOCK_GEN_C}")
    set(EXT_LOCK_PROTO_INC "${CMAKE_CURRENT_BINARY_DIR}")
else()
    set(EXT_LOCK_PROTO_SRC "${CMAKE_SOURCE_DIR}/tools/ext-session-lock-v1-client-protocol.c")
    set(EXT_LOCK_PROTO_INC "${CMAKE_SOURCE_DIR}/tools")
endif()

# Check for PAM
find_library(PAM_LIBRARY pam)
find_path(PAM_INCLUDE_DIR security/pam_appl.h
    PATHS /usr/include /usr/local/include
    PATH_SUFFIXES security
)

add_executable(tinexus-lock
    main.cpp
    LockBridge.cpp
    LockBridge.hpp
    ExtSessionLockClient.cpp
    ExtSessionLockClient.hpp
    AttemptLimiter.hpp
    GreetdClient.cpp
    GreetdClient.h
    ${EXT_LOCK_PROTO_SRC}
)

target_include_directories(tinexus-lock PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${EXT_LOCK_PROTO_INC}
)

target_link_libraries(tinexus-lock PRIVATE
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::WaylandClient
    Qt6::DBus
    Qt6::Network
    PkgConfig::WAYLAND_CLIENT
    PkgConfig::XKBCOMMON
)

if(LayerShellQt_FOUND)
    target_link_libraries(tinexus-lock PRIVATE LayerShellQt::Interface)
    target_compile_definitions(tinexus-lock PRIVATE HAVE_LAYERSHELL=1)
    message(STATUS "tinexus-lock: LayerShellQt linked")
endif()

if(PAM_LIBRARY AND PAM_INCLUDE_DIR)
    message(STATUS "PAM found: ${PAM_LIBRARY} — tinexus-lock will use real PAM authentication")
    target_link_libraries(tinexus-lock PRIVATE ${PAM_LIBRARY})
    target_compile_definitions(tinexus-lock PRIVATE TINEXUS_LOCK_HAS_PAM=1)
else()
    message(WARNING "libpam-dev not found — tinexus-lock will use stub authentication")
    target_compile_definitions(tinexus-lock PRIVATE TINEXUS_LOCK_HAS_PAM=0)
endif()

add_executable(test-lock-live
    test_lock_live.cpp
    LockBridge.cpp
    LockBridge.hpp
    AttemptLimiter.hpp
    GreetdClient.cpp
    GreetdClient.h
)
target_include_directories(test-lock-live PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/common/include
)
target_link_libraries(test-lock-live PRIVATE
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    Qt6::Network
)
if(PAM_LIBRARY AND PAM_INCLUDE_DIR)
    target_link_libraries(test-lock-live PRIVATE ${PAM_LIBRARY})
    target_compile_definitions(test-lock-live PRIVATE TINEXUS_LOCK_HAS_PAM=1)
else()
    target_compile_definitions(test-lock-live PRIVATE TINEXUS_LOCK_HAS_PAM=0)
endif()
set_target_properties(test-lock-live PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")


set_target_properties(tinexus-lock PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
install(TARGETS tinexus-lock RUNTIME DESTINATION bin)
