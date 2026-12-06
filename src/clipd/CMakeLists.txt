# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexus-clipd
    main.cpp
    clipboard_history.cpp
)

target_include_directories(tinexus-clipd PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_BINARY_DIR}/protocols
)

target_link_libraries(tinexus-clipd PRIVATE
    tinexus_common
    tinexus_protocols_client
    wayland-client
    systemd
    tinexus_warnings
    tinexus_sanitizers
)

install(TARGETS tinexus-clipd RUNTIME DESTINATION bin)
