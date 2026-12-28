# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexus-session
    main.cpp
    env_bootstrap.cpp
    autostart_parser.cpp
    session_manager.cpp
    sleep_inhibitor.cpp
    shutdown_inhibitor.cpp
)

target_include_directories(tinexus-session PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

find_package(PkgConfig QUIET)
pkg_check_modules(SYSTEMD QUIET libsystemd)
pkg_check_modules(UDEV REQUIRED IMPORTED_TARGET libudev)

target_link_libraries(tinexus-session PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    systemd
    PkgConfig::UDEV
)

install(TARGETS tinexus-session RUNTIME DESTINATION bin)
