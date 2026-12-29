# SPDX-License-Identifier: GPL-2.0-or-later
include_directories(${CMAKE_SOURCE_DIR}/src/ui_helpers/include)
cmake_minimum_required(VERSION 3.28)
project(tinexus-shell VERSION 1.0.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    GuiPrivate
    Quick
    Qml
    DBus
    WaylandClient
    Svg
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

find_package(LayerShellQt QUIET)

# ── Main Shell Binary ─────────────────────────────────────────────────────────
add_executable(tinexus-shell
    main.cpp
    ShellBridge.cpp
    ShellBridge.hpp
    WindowThumbnailProvider.hpp
)

target_include_directories(tinexus-shell PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_link_libraries(tinexus-shell PRIVATE
    tinexus_common
    tinexus_protocols_client
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Quick
    Qt6::Qml
    Qt6::DBus
    Qt6::WaylandClient
    Qt6::Svg
    wayland-client
    tinexus_warnings
)

if(LayerShellQt_FOUND)
    target_link_libraries(tinexus-shell PRIVATE LayerShellQt::Interface)
    target_compile_definitions(tinexus-shell PRIVATE HAVE_LAYERSHELL=1)
    message(STATUS "tinexus-shell: LayerShellQt linked")
else()
    message(STATUS "tinexus-shell: LayerShellQt not found — running in fallback QWindow mode")
endif()

install(TARGETS tinexus-shell RUNTIME DESTINATION bin)
install(FILES
    "${CMAKE_SOURCE_DIR}/assets/icons/status/ac-adapter.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/audio-headphones.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/audio-input-microphone.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/audio-speakers.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/audio-volume-high.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/audio-volume-low.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/audio-volume-medium.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/audio-volume-muted.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-caution.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-charging.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-level-0.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-level-100.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-level-20.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-level-40.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-level-60.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-level-80.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/battery-low.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/bluetooth-disabled.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/bluetooth.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/changes-prevent.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/dialog-information.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/dialog-warning.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/display-brightness-high.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/display-brightness-low.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/display-brightness-medium.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/display-brightness.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/edit-find.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/edit-paste.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/emblem-ok.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/go-next.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/go-previous.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/input-keyboard.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/input-mouse.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/media-optical-audio.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/media-playback-pause.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/media-playback-start.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/media-skip-backward.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/media-skip-forward.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/microphone-sensitivity-muted.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wired-offline.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wired.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wireless-offline.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wireless-signal-excellent.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wireless-signal-good.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wireless-signal-none.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wireless-signal-ok.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/network-wireless-signal-weak.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/notification-disabled.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/notification-new.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/notification.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/phone.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/polkit-shield-lock.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/power-profile-balanced.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/power-profile-performance.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/power-profile-power-saver.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/preferences-system-network.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/preferences-system-notifications.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/preferences-system.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/projection-extend.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/projection-external-only.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/projection-mirror.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/system-lock-screen.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/system-log-out.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/system-reboot.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/system-shutdown.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/system-software-install.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/system-software-update.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/utilities-system-monitor.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/video-display.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/view-app-grid.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/view-conceal.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/view-refresh.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/view-reveal.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/weather-clear-night.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/weather-clear.svg"
    "${CMAKE_SOURCE_DIR}/assets/icons/status/window-close.svg"
    DESTINATION share/tinexus/icons/status
)

# ── Offscreen Visual Render Test ──────────────────────────────────────────────
add_executable(test-shell-render
    test_shell_render.cpp
    ShellBridge.cpp
    ShellBridge.hpp
    WindowThumbnailProvider.hpp
)

target_include_directories(test-shell-render PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_link_libraries(test-shell-render PRIVATE
    tinexus_common
    tinexus_protocols_client
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Quick
    Qt6::Qml
    Qt6::DBus
    Qt6::Svg
    wayland-client
    tinexus_warnings
)

set_target_properties(test-shell-render PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Aura Hub Gap Click-to-Close & Per-Tile Blur Test ─────────────────────────
find_package(Qt6 QUIET COMPONENTS Test)
if(Qt6Test_FOUND)
    add_executable(test-aurahub-gaps
        test_aurahub_gaps.cpp
    )
    target_link_libraries(test-aurahub-gaps PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::Qml
        Qt6::Test
        tinexus_warnings
    )
    set_target_properties(test-aurahub-gaps PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_test(NAME shell-aurahub-gaps COMMAND test-aurahub-gaps "${CMAKE_SOURCE_DIR}")

    add_executable(test-power-dialog-cancel
        test_power_dialog_cancel.cpp
    )
    target_link_libraries(test-power-dialog-cancel PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::Qml
        Qt6::Test
        tinexus_warnings
    )
    set_target_properties(test-power-dialog-cancel PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_test(NAME shell-power-dialog-cancel COMMAND test-power-dialog-cancel "${CMAKE_SOURCE_DIR}")

    add_executable(test-graceful-shutdown-ui
        test_graceful_shutdown_ui.cpp
    )
    target_link_libraries(test-graceful-shutdown-ui PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::Qml
        Qt6::Test
        tinexus_warnings
    )
    set_target_properties(test-graceful-shutdown-ui PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_test(NAME shell-graceful-shutdown-ui COMMAND test-graceful-shutdown-ui "${CMAKE_SOURCE_DIR}")

    add_executable(test-screenshot-preview
        test_screenshot_preview.cpp
        ShellBridge.cpp
        ShellBridge.hpp
        WindowThumbnailProvider.hpp
    )
    target_include_directories(test-screenshot-preview PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src/common/include
        ${CMAKE_SOURCE_DIR}/src/ipcd/include
    )
    target_link_libraries(test-screenshot-preview PRIVATE
        tinexus_common
        tinexus_protocols_client
        Qt6::Core
        Qt6::Gui
        Qt6::GuiPrivate
        Qt6::Quick
        Qt6::Qml
        Qt6::DBus
        Qt6::Svg
        Qt6::Test
        wayland-client
        tinexus_warnings
    )
    set_target_properties(test-screenshot-preview PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_test(NAME shell-screenshot-preview COMMAND test-screenshot-preview "${CMAKE_SOURCE_DIR}")

    add_executable(test-appgrid-overview
        test_appgrid_overview.cpp
        ShellBridge.cpp
        ShellBridge.hpp
        WindowThumbnailProvider.hpp
    )
    target_include_directories(test-appgrid-overview PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src/common/include
        ${CMAKE_SOURCE_DIR}/src/ipcd/include
    )
    target_link_libraries(test-appgrid-overview PRIVATE
        tinexus_common
        tinexus_protocols_client
        Qt6::Core
        Qt6::Gui
        Qt6::GuiPrivate
        Qt6::Quick
        Qt6::Qml
        Qt6::DBus
        Qt6::Svg
        Qt6::Test
        wayland-client
        tinexus_warnings
    )
    set_target_properties(test-appgrid-overview PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_test(NAME shell-appgrid-overview COMMAND test-appgrid-overview "${CMAKE_SOURCE_DIR}")
endif()

# ── Live Functional Verification Test ─────────────────────────────────────────
add_executable(test-shell-live
    test_shell_live.cpp
    ShellBridge.cpp
    ShellBridge.hpp
    WindowThumbnailProvider.hpp
)
target_include_directories(test-shell-live PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)
target_link_libraries(test-shell-live PRIVATE
    tinexus_common
    tinexus_protocols_client
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Quick
    Qt6::Qml
    Qt6::DBus
    Qt6::Svg
    wayland-client
    tinexus_warnings
)
set_target_properties(test-shell-live PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

