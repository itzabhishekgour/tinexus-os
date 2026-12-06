# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)
project(tinexus-screencast-chooser VERSION ${PROJECT_VERSION} LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Quick
    Qml
    WaylandClient
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

find_package(LayerShellQt QUIET)

add_executable(tinexus-screencast-chooser
    main.cpp
)

target_include_directories(tinexus-screencast-chooser PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus-screencast-chooser PRIVATE
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::WaylandClient
)

if(LayerShellQt_FOUND)
    target_link_libraries(tinexus-screencast-chooser PRIVATE LayerShellQt::Interface)
    target_compile_definitions(tinexus-screencast-chooser PRIVATE HAVE_LAYERSHELL=1)
endif()

set_target_properties(tinexus-screencast-chooser PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

install(TARGETS tinexus-screencast-chooser RUNTIME DESTINATION bin)
install(DIRECTORY qml DESTINATION share/tinexus/screencast-chooser)
