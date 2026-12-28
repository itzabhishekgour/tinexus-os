# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)
include_directories(${CMAKE_SOURCE_DIR}/src/ui_helpers/include)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml Widgets Svg DBus)

add_executable(tinexus-edit
    main.cpp
    EditorBridge.cpp
    EditorBridge.hpp
    EditorRecoveryStore.hpp
)

target_include_directories(tinexus-edit PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus-edit PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::Widgets
    Qt6::Svg
    Qt6::DBus
    tinexus_chooser_core
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

set(TINEXUS_EDITOR_QML_SRC "${CMAKE_CURRENT_SOURCE_DIR}/qml")
set(TINEXUS_EDITOR_QML_DEST "${CMAKE_BINARY_DIR}/bin/qml/editor")
set(TINEXUS_COMMON_QML_DEST "${CMAKE_BINARY_DIR}/bin/common/qml")
add_custom_command(TARGET tinexus-edit POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_EDITOR_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin/qml/portal-chooser"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_COMMON_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${TINEXUS_EDITOR_QML_SRC}/EditorWindow.qml"
        "${TINEXUS_EDITOR_QML_DEST}/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/src/portal-chooser/qml/TinexusFileChooser.qml"
        "${CMAKE_SOURCE_DIR}/src/portal-chooser/qml/PortalChooserWindow.qml"
        "${CMAKE_BINARY_DIR}/bin/qml/portal-chooser/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowControls.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/Theme.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/JellyFluid.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/RoundedWindowFrame.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/TinexusAboutWindow.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowResizeEdges.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/BaseModal.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/qmldir"
        "${TINEXUS_COMMON_QML_DEST}/"
    COMMENT "Deploying tinexus-edit QML files to ${TINEXUS_EDITOR_QML_DEST}"
    VERBATIM
)

install(TARGETS tinexus-edit RUNTIME DESTINATION bin)
install(FILES data/whats-new.json DESTINATION share/tinexus/editor)
install(FILES
    "${TINEXUS_EDITOR_QML_SRC}/EditorWindow.qml"
    DESTINATION share/tinexus/editor/qml
)
install(FILES
    "${CMAKE_SOURCE_DIR}/src/common/qml/WindowControls.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/Theme.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/JellyFluid.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/RoundedWindowFrame.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/TinexusAboutWindow.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/WindowResizeEdges.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/BaseModal.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/qmldir"
    DESTINATION share/tinexus/common/qml
)
