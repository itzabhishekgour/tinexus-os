cmake_minimum_required(VERSION 3.28)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml Widgets Svg DBus)

add_executable(tinexus-edit
    main.cpp
    EditorBridge.cpp
    EditorBridge.hpp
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
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

set(TINEXUS_EDITOR_QML_SRC "${CMAKE_CURRENT_SOURCE_DIR}/qml")
set(TINEXUS_EDITOR_QML_DEST "${CMAKE_BINARY_DIR}/bin/qml/editor")
add_custom_command(TARGET tinexus-edit POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TINEXUS_EDITOR_QML_DEST}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${TINEXUS_EDITOR_QML_SRC}/EditorWindow.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/MacTrafficLights.qml"
        "${TINEXUS_EDITOR_QML_DEST}/"
    COMMENT "Deploying tinexus-edit QML files to ${TINEXUS_EDITOR_QML_DEST}"
)

install(TARGETS tinexus-edit RUNTIME DESTINATION bin)
install(FILES
    "${TINEXUS_EDITOR_QML_SRC}/EditorWindow.qml"
    "${CMAKE_SOURCE_DIR}/src/common/qml/MacTrafficLights.qml"
    DESTINATION share/tinexus-edit/qml
)
