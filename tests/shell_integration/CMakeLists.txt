# SPDX-License-Identifier: GPL-2.0-or-later
# ==============================================================================
# tests/shell_integration/CMakeLists.txt
#
# test-shell-integration — Qt6 Shell Integration Suite
# Validates all blockers for: tinexus-shell, tinexus-dock, tinexus-launcher
#
# GATES:
#   1. zwlr_layer_shell_v1 integration (layer-shell-qt probe)
#   2. QSocketNotifier IPC pattern (replaces txui::WaylandEventLoop::add_fd)
#   3. SpringState portable port golden-value verification
#
# Build options:
#   -DSHELL_INTEGRATION_LAYERSHELL=ON   Build WITH layer-shell-qt for live surface test
#                                (requires layer-shell-qt installed on build host)
#
# Usage:
#   cmake --build . --target test-shell-integration
#   ./bin/test-shell-integration                 # full test
#   ./bin/test-shell-integration --headless      # skip layer-shell (CI safe)
#   ./bin/test-shell-integration --ipc-messages 5000  # load test with 5000 messages
# ==============================================================================

cmake_minimum_required(VERSION 3.28)

# ── Qt6 discovery ─────────────────────────────────────────────────────────────
find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Quick
    Qml
    WaylandClient
)

# Enable Qt6 automatic tools
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

# ── Gate binary ───────────────────────────────────────────────────────────────
add_executable(test-shell-integration
    main.cpp
    IpcBridge.cpp      # MOC-only stub — generates QObject vtable for IpcBridge
    SpringBridge.cpp   # MOC-only stub — generates QObject vtable for SpringBridge
)

target_include_directories(test-shell-integration PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/ipcd/include   # for protocol/header.hpp, dock_protocol.hpp
    ${CMAKE_SOURCE_DIR}/include            # for txui/animation/SpringState.hpp (golden ref)
)

target_link_libraries(test-shell-integration PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::WaylandClient
    tinexus_warnings
)

target_compile_features(test-shell-integration PRIVATE cxx_std_20)

# ── Optional: layer-shell-qt live surface test ────────────────────────────────
option(SHELL_INTEGRATION_LAYERSHELL
    "Build test-shell-integration with layer-shell-qt for live zwlr_layer_shell_v1 surface test"
    OFF)

if(SHELL_INTEGRATION_LAYERSHELL)
    # Try both KDE and standalone layer-shell-qt package names
    find_package(LayerShellQt QUIET)
    if(NOT LayerShellQt_FOUND)
        # Ubuntu/Debian: libqt6-layer-shell-dev or manually installed
        find_library(LAYERSHELLQT_LIB NAMES LayerShellQt LayerShellQtInterface
            PATHS /usr/lib /usr/local/lib)
        find_path(LAYERSHELLQT_INCLUDE NAMES LayerShellQt/Window
            PATHS /usr/include /usr/local/include)
        if(LAYERSHELLQT_LIB AND LAYERSHELLQT_INCLUDE)
            message(STATUS "shell-integration: Found layer-shell-qt manually at ${LAYERSHELLQT_LIB}")
            target_include_directories(test-shell-integration PRIVATE ${LAYERSHELLQT_INCLUDE})
            target_link_libraries(test-shell-integration PRIVATE ${LAYERSHELLQT_LIB})
            target_compile_definitions(test-shell-integration PRIVATE SHELL_INTEGRATION_HAS_LAYERSHELL=1)
        else()
            message(WARNING
                "shell-integration: SHELL_INTEGRATION_LAYERSHELL=ON but layer-shell-qt not found.\n"
                "  Install: pacman -S layer-shell-qt6  OR  apt install qt6-layer-shell\n"
                "  Then re-run cmake. Building without live layer-shell test.")
        endif()
    else()
        message(STATUS "shell-integration: Using LayerShellQt::Interface from find_package()")
        target_link_libraries(test-shell-integration PRIVATE LayerShellQt::Interface)
        target_compile_definitions(test-shell-integration PRIVATE SHELL_INTEGRATION_HAS_LAYERSHELL=1)
    endif()
else()
    message(STATUS "shell-integration: SHELL_INTEGRATION_LAYERSHELL=OFF — skipping live layer-shell "
        "surface creation (add -DSHELL_INTEGRATION_LAYERSHELL=ON to enable)")
endif()

# ── Output directory ──────────────────────────────────────────────────────────
set_target_properties(test-shell-integration PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── CTest integration ─────────────────────────────────────────────────────────
add_test(NAME shell-integration-headless
    COMMAND test-shell-integration --headless --ipc-messages 1000
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

add_test(NAME shell-spring-golden
    COMMAND test-shell-integration --headless --ipc-messages 0
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

add_test(NAME shell-dock-render
    COMMAND test-dock-render
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

add_test(NAME shell-window-render
    COMMAND test-shell-render
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

add_test(NAME shell-launcher-render
    COMMAND test-launcher-render
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

set_tests_properties(shell-integration-headless shell-spring-golden shell-dock-render shell-window-render shell-launcher-render PROPERTIES
    LABELS "shell;render"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software"
    TIMEOUT 60)

message(STATUS "shell-integration: CMakeLists.txt configured.")
message(STATUS "  Build: cmake --build . --target test-shell-integration")
message(STATUS "  Run:   ./bin/test-shell-integration [--headless] [--ipc-messages N]")
