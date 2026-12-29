# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBARCHIVE REQUIRED IMPORTED_TARGET libarchive)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    DBus
    Gui
    Qml
    Quick
    Svg
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

add_library(tinexus_app_installer_core STATIC
    SafeArchiveExtractor.cpp
    SafeArchiveExtractor.hpp
    AppPackageInspector.cpp
    AppPackageInspector.hpp
    UserAppStore.cpp
    UserAppStore.hpp
    DebVersionGate.hpp
    SubprocessHelper.hpp
)

target_include_directories(tinexus_app_installer_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus_app_installer_core PUBLIC
    PkgConfig::LIBARCHIVE
    tinexus_warnings
)

add_executable(tinexus-app-installer
    main.cpp
    InstallerBridge.cpp
    InstallerBridge.hpp
    PackageKitClient.cpp
    PackageKitClient.hpp
)

target_include_directories(tinexus-app-installer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ui_helpers/include
)

target_link_libraries(tinexus-app-installer PRIVATE
    tinexus_app_installer_core
    tinexus_chooser_core
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::Svg
)

set_target_properties(tinexus-app-installer PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

set(INSTALLER_STAGED_QML_OUT "${CMAKE_BINARY_DIR}/bin/qml/app-installer/InstallerWindow.qml")
add_custom_command(
    OUTPUT "${INSTALLER_STAGED_QML_OUT}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin/qml/app-installer"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin/qml/portal-chooser"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin/common/qml"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/qml/InstallerWindow.qml"
        "${INSTALLER_STAGED_QML_OUT}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/src/portal-chooser/qml/TinexusFileChooser.qml"
        "${CMAKE_SOURCE_DIR}/src/portal-chooser/qml/PortalChooserWindow.qml"
        "${CMAKE_BINARY_DIR}/bin/qml/portal-chooser/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowControls.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/Theme.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/JellyFluid.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/RoundedWindowFrame.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/WindowResizeEdges.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/BaseModal.qml"
        "${CMAKE_SOURCE_DIR}/src/common/qml/qmldir"
        "${CMAKE_BINARY_DIR}/bin/common/qml/"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/qml/InstallerWindow.qml"
        "${CMAKE_SOURCE_DIR}/src/portal-chooser/qml/TinexusFileChooser.qml"
        "${CMAKE_SOURCE_DIR}/src/portal-chooser/qml/PortalChooserWindow.qml"
    VERBATIM
)
add_custom_target(stage_installer_qml ALL DEPENDS "${INSTALLER_STAGED_QML_OUT}")
add_dependencies(tinexus-app-installer stage_installer_qml)

install(TARGETS tinexus-app-installer RUNTIME DESTINATION bin)
install(FILES qml/InstallerWindow.qml DESTINATION share/tinexus/app-installer/qml)

add_executable(unit_test_app_installer_core
    test_app_installer_core.cpp
)

target_link_libraries(unit_test_app_installer_core PRIVATE
    tinexus_app_installer_core
    tinexus_warnings
)

set_target_properties(unit_test_app_installer_core PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_test(NAME unit_test_app_installer_core COMMAND unit_test_app_installer_core)

add_executable(test_packagekit_client
    test_packagekit_client.cpp
    InstallerBridge.cpp
    InstallerBridge.hpp
    PackageKitClient.cpp
    PackageKitClient.hpp
)

target_include_directories(test_packagekit_client PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(test_packagekit_client PRIVATE
    tinexus_app_installer_core
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
)

set_target_properties(test_packagekit_client PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME test_packagekit_client COMMAND "${DBUS_RUN_SESSION}" -- "$<TARGET_FILE:test_packagekit_client>")
endif()

add_executable(test_installer_qml_keys
    test_installer_qml_keys.cpp
    InstallerBridge.cpp
    InstallerBridge.hpp
    PackageKitClient.cpp
    PackageKitClient.hpp
)

target_include_directories(test_installer_qml_keys PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ui_helpers/include
)

target_link_libraries(test_installer_qml_keys PRIVATE
    tinexus_app_installer_core
    tinexus_chooser_core
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::Svg
)

set_target_properties(test_installer_qml_keys PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_test(NAME test_installer_qml_keys COMMAND test_installer_qml_keys)
