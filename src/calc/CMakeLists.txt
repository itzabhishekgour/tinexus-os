# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)
include_directories(${CMAKE_SOURCE_DIR}/src/ui_helpers/include)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml Svg DBus)

add_executable(tinexus-calc
    main.cpp
    CalcBridge.cpp
    CalcBridge.hpp
    CalcEngine.cpp
    CalcEngine.hpp
)

target_include_directories(tinexus-calc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus-calc PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::DBus
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

set(TINEXUS_CALC_QML_SRC "${CMAKE_CURRENT_SOURCE_DIR}/qml")
set(TINEXUS_CALC_QML_DEST "${CMAKE_BINARY_DIR}/bin/qml/calc")
set(TINEXUS_COMMON_QML_DEST "${CMAKE_BINARY_DIR}/bin/common/qml")
add_custom_command(TARGET tinexus-calc POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_CALC_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_COMMON_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${TINEXUS_CALC_QML_SRC}/CalcWindow.qml"
        "${TINEXUS_CALC_QML_DEST}/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowControls.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/Theme.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/JellyFluid.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/RoundedWindowFrame.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/TinexusAboutWindow.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowResizeEdges.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/TinexusSlider.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/qmldir"
        "${TINEXUS_COMMON_QML_DEST}/"
    COMMENT "Deploying tinexus-calc QML files to ${TINEXUS_CALC_QML_DEST}"
    VERBATIM
)

install(TARGETS tinexus-calc RUNTIME DESTINATION bin)
install(FILES data/whats-new.json DESTINATION share/tinexus/calc)
install(FILES
    "${TINEXUS_CALC_QML_SRC}/CalcWindow.qml"
    DESTINATION share/tinexus/calc/qml
)
install(FILES
    "${CMAKE_SOURCE_DIR}/src/common/qml/WindowControls.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/Theme.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/JellyFluid.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/RoundedWindowFrame.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/TinexusAboutWindow.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/WindowResizeEdges.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/TinexusSlider.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/qmldir"
    DESTINATION share/tinexus/common/qml
)
