# SPDX-License-Identifier: GPL-2.0-or-later
# Core D-Bus Notification Service (Pure C++20 + sd-bus)
add_executable(tinexus-notifications
    main_daemon.cpp
    notification_item.cpp
    dnd_manager.cpp
    notification_manager.cpp
    notification_server.cpp
    dbus_server.cpp
)

target_include_directories(tinexus-notifications PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(tinexus-notifications PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    systemd
)

install(TARGETS tinexus-notifications RUNTIME DESTINATION bin)
