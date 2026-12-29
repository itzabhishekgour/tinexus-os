# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)
project(tinexus-polkit-agent VERSION 1.0.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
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
find_package(PolkitQt6-1 QUIET)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
endif()

add_executable(tinexus-polkit-agent
    main.cpp
    PolkitAgentBridge.cpp
    PolkitAgentBridge.hpp
    PolkitCallerVerifier.cpp
    PolkitCallerVerifier.hpp
    PolkitIconProvider.hpp
)

target_compile_definitions(tinexus-polkit-agent PRIVATE
    TINEXUS_STATUS_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/status"
)

target_include_directories(tinexus-polkit-agent PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/common/include
    /usr/include/polkit-qt6-1
)

target_link_libraries(tinexus-polkit-agent PRIVATE
    tinexus_common
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::DBus
    Qt6::WaylandClient
    Qt6::Svg
    PkgConfig::SYSTEMD
    wayland-client
    tinexus_warnings
)

if(PolkitQt6-1_FOUND)
    target_link_libraries(tinexus-polkit-agent PRIVATE PolkitQt6-1::Agent PolkitQt6-1::Core)
else()
    target_link_libraries(tinexus-polkit-agent PRIVATE polkit-qt6-agent-1 polkit-qt6-core-1)
endif()

if(LayerShellQt_FOUND)
    target_link_libraries(tinexus-polkit-agent PRIVATE LayerShellQt::Interface)
    target_compile_definitions(tinexus-polkit-agent PRIVATE HAVE_LAYERSHELL=1)
endif()

install(TARGETS tinexus-polkit-agent RUNTIME DESTINATION bin)
