# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexus-settings
    main.cpp
    config_store.cpp
    schema_validator.cpp
    settings_daemon.cpp
)

target_include_directories(tinexus-settings PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_link_libraries(tinexus-settings PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    systemd
)

install(TARGETS tinexus-settings RUNTIME DESTINATION bin)
