# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)
include_directories(${CMAKE_SOURCE_DIR}/src/ui_helpers/include)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml Widgets Svg DBus)

add_executable(tinexus-photos
    main.cpp
    PhotosBridge.cpp
    PhotosBridge.hpp
)

target_include_directories(tinexus-photos PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus-photos PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::Widgets
    Qt6::Svg
    Qt6::DBus
    tinexus_files_core
    tinexus_chooser_core
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

set(TINEXUS_PHOTOS_QML_SRC "${CMAKE_CURRENT_SOURCE_DIR}/qml")
set(TINEXUS_PHOTOS_QML_DEST "${CMAKE_BINARY_DIR}/bin/qml/photos")
set(TINEXUS_COMMON_QML_DEST "${CMAKE_BINARY_DIR}/bin/common/qml")
add_custom_command(TARGET tinexus-photos POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_PHOTOS_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_COMMON_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${TINEXUS_PHOTOS_QML_SRC}/PhotosWindow.qml"
        "${TINEXUS_PHOTOS_QML_DEST}/"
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
    COMMENT "Deploying tinexus-photos QML files to ${TINEXUS_PHOTOS_QML_DEST}"
    VERBATIM
)

install(TARGETS tinexus-photos RUNTIME DESTINATION bin)
install(FILES data/whats-new.json DESTINATION share/tinexus/photos)
install(FILES
    "${TINEXUS_PHOTOS_QML_SRC}/PhotosWindow.qml"
    DESTINATION share/tinexus/photos/qml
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
