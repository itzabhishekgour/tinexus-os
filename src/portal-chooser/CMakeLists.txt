# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate Quick Qml Svg DBus)

add_library(tinexus_chooser_core STATIC
    FileChooserBridge.cpp
    FileChooserBridge.hpp
)

target_include_directories(tinexus_chooser_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus_chooser_core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    tinexus_common
    tinexus_warnings
)

# Non-QML supervisor daemon implementing org.freedesktop.impl.portal.FileChooser
add_executable(tinexus-portal-chooser
    supervisor_main.cpp
    PortalSupervisor.cpp
    PortalSupervisor.hpp
)

target_include_directories(tinexus-portal-chooser PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus-portal-chooser PRIVATE
    Qt6::Core
    Qt6::DBus
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

# Child UI process hosting PortalChooserWindow.qml / TinexusFileChooser.qml
add_executable(tinexus-chooser-ui
    main.cpp
)

target_include_directories(tinexus-chooser-ui PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ui_helpers/include
)

target_link_libraries(tinexus-chooser-ui PRIVATE
    tinexus_chooser_core
    tinexus_protocols_client
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::DBus
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

set(TINEXUS_CHOOSER_QML_SRC "${CMAKE_CURRENT_SOURCE_DIR}/qml")
set(TINEXUS_CHOOSER_QML_DEST "${CMAKE_BINARY_DIR}/bin/qml/portal-chooser")
set(TINEXUS_COMMON_QML_DEST "${CMAKE_BINARY_DIR}/bin/common/qml")
add_custom_command(TARGET tinexus-chooser-ui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_CHOOSER_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_COMMON_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${TINEXUS_CHOOSER_QML_SRC}/TinexusFileChooser.qml"
        "${TINEXUS_CHOOSER_QML_SRC}/PortalChooserWindow.qml"
        "${TINEXUS_CHOOSER_QML_DEST}/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowControls.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/Theme.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/JellyFluid.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/RoundedWindowFrame.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowResizeEdges.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/BaseModal.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/qmldir"
        "${TINEXUS_COMMON_QML_DEST}/"
    COMMENT "Deploying tinexus-chooser-ui QML files"
    VERBATIM
)

install(TARGETS tinexus-portal-chooser RUNTIME DESTINATION bin)
install(TARGETS tinexus-chooser-ui RUNTIME DESTINATION libexec)
install(FILES
    "${TINEXUS_CHOOSER_QML_SRC}/TinexusFileChooser.qml"
    "${TINEXUS_CHOOSER_QML_SRC}/PortalChooserWindow.qml"
    DESTINATION share/tinexus/portal-chooser/qml
)
