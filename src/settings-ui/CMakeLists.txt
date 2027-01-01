# SPDX-License-Identifier: GPL-2.0-or-later
include_directories(${CMAKE_SOURCE_DIR}/src/ui_helpers/include)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
find_library(PAM_LIBRARY pam)
find_path(PAM_INCLUDE_DIR security/pam_appl.h
    PATHS /usr/include /usr/local/include
    PATH_SUFFIXES security
)

find_package(Qt6 COMPONENTS Core Gui Widgets Quick Qml QuickControls2 DBus Svg WaylandClient QUIET)

if(Qt6_FOUND)
    set(SETTINGS_CONTROLLER_SRCS
        qt/controllers/DisplayController.cpp
        qt/controllers/AudioController.cpp
        qt/controllers/NetworkController.cpp
        qt/controllers/PersonalizationController.cpp
        qt/controllers/SystemController.cpp
        qt/controllers/AboutController.cpp
        qt/controllers/PrivacyController.cpp
        qt/controllers/SearchController.cpp
        qt/controllers/BluetoothController.cpp
        qt/controllers/UsersController.cpp
        qt/controllers/ShortcutsController.cpp
        qt/controllers/DockController.cpp
        qt/controllers/DateTimeController.cpp
        qt/controllers/DateTimeController.hpp
    )

    # Qt6 QML Settings Application
    add_executable(tinexus-settings-ui
        qt/main_qt.cpp
        qt/SettingsBridge.cpp
        qt/SettingsAdaptor.cpp
        qt/SettingsAdaptor.hpp
        include/settings-ui/SettingsAdaptor.hpp
        WifiManager.cpp
        ${SETTINGS_CONTROLLER_SRCS}
    )

    set_target_properties(tinexus-settings-ui PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )

    target_include_directories(tinexus-settings-ui PRIVATE include qt ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/ipcd/include)

    target_link_libraries(tinexus-settings-ui PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Quick
        Qt6::Qml
        Qt6::QuickControls2
        Qt6::DBus
        Qt6::Svg
        Qt6::WaylandClient
        PkgConfig::WAYLAND_CLIENT
        tinexus_protocols
        tinexus_chooser_core
        tinexus_common
        tinexus_warnings
        tinexus-guard
    )
    if(TARGET tinexus-settings-ui)
        install(TARGETS tinexus-settings-ui RUNTIME DESTINATION bin)
    endif()

    add_executable(test-settings-bridge-critical
        qt/test_settings_bridge_critical.cpp
        qt/SettingsBridge.cpp
        qt/SettingsAdaptor.cpp
        qt/SettingsAdaptor.hpp
        include/settings-ui/SettingsAdaptor.hpp
        ${SETTINGS_CONTROLLER_SRCS}
        WifiManager.cpp
    )
    set_target_properties(test-settings-bridge-critical PROPERTIES
        AUTOMOC ON
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_include_directories(test-settings-bridge-critical PRIVATE include qt ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/ipcd/include)
    target_compile_definitions(test-settings-bridge-critical PRIVATE TINEXUS_SRC_DIR="${CMAKE_SOURCE_DIR}")
    target_link_libraries(test-settings-bridge-critical PRIVATE
        tinexus_common
        tinexus-guard
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Widgets
        Qt6::DBus
        Qt6::Svg
    )
    if(PAM_LIBRARY AND PAM_INCLUDE_DIR)
        target_include_directories(test-settings-bridge-critical PRIVATE ${PAM_INCLUDE_DIR})
        target_link_libraries(test-settings-bridge-critical PRIVATE ${PAM_LIBRARY})
        target_compile_definitions(test-settings-bridge-critical PRIVATE TINEXUS_SETTINGS_HAS_PAM=1)
    endif()
    add_test(NAME test_settings_toml_scoping COMMAND test-settings-bridge-critical toml-scoping)
    add_test(NAME test_settings_load_no_rewrite COMMAND test-settings-bridge-critical load-no-rewrite)
    add_test(NAME test_settings_async_safety COMMAND test-settings-bridge-critical async-safety)
    add_test(NAME test_settings_proxy_test_state COMMAND test-settings-bridge-critical proxy-test-state)

    # Qt6 Visual Test Renderers
    add_executable(test-display-scale-persistence
        qt/test_display_scale_persistence.cpp
        qt/SettingsBridge.cpp
        qt/SettingsAdaptor.cpp
        qt/SettingsAdaptor.hpp
        include/settings-ui/SettingsAdaptor.hpp
        WifiManager.cpp
        ${SETTINGS_CONTROLLER_SRCS}
    )
    set_target_properties(test-display-scale-persistence PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_include_directories(test-display-scale-persistence PRIVATE include qt ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/ipcd/include)
    target_link_libraries(test-display-scale-persistence PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Quick
        Qt6::Qml
        Qt6::QuickControls2
        Qt6::DBus
        Qt6::Svg
        tinexus_common
        tinexus_warnings
        tinexus-guard
    )
    add_test(NAME test_display_scale_persistence COMMAND test-display-scale-persistence)

    add_executable(test-display-hotplug-refresh
        qt/test_display_hotplug_refresh.cpp
        qt/SettingsBridge.cpp
        qt/SettingsAdaptor.cpp
        qt/SettingsAdaptor.hpp
        include/settings-ui/SettingsAdaptor.hpp
        WifiManager.cpp
        ${SETTINGS_CONTROLLER_SRCS}
    )
    set_target_properties(test-display-hotplug-refresh PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_include_directories(test-display-hotplug-refresh PRIVATE include qt ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/ipcd/include)
    target_compile_definitions(test-display-hotplug-refresh PRIVATE
        TINEXUS_SETTINGS_QML_DIR="${CMAKE_SOURCE_DIR}/src/settings-ui/qml"
    )
    target_link_libraries(test-display-hotplug-refresh PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Quick
        Qt6::Qml
        Qt6::QuickControls2
        Qt6::DBus
        Qt6::Svg
        tinexus_common
        tinexus_warnings
        tinexus-guard
    )
    add_test(NAME test_display_hotplug_refresh COMMAND test-display-hotplug-refresh)

    add_executable(test-settings-render
        test_settings_render.cpp
        qt/SettingsBridge.cpp
        qt/SettingsAdaptor.cpp
        qt/SettingsAdaptor.hpp
        include/settings-ui/SettingsAdaptor.hpp
        WifiManager.cpp
        ${SETTINGS_CONTROLLER_SRCS}
    )
    set_target_properties(test-settings-render PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_include_directories(test-settings-render PRIVATE include qt ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/ipcd/include)
    target_link_libraries(test-settings-render PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Quick
        Qt6::Qml
        Qt6::QuickControls2
        Qt6::DBus
        Qt6::Svg
        tinexus_common
        tinexus_warnings
        tinexus-guard
    )

    add_executable(test-settings-wifi-render
        test_settings_wifi_render.cpp
        qt/SettingsBridge.cpp
        qt/SettingsAdaptor.cpp
        qt/SettingsAdaptor.hpp
        include/settings-ui/SettingsAdaptor.hpp
        WifiManager.cpp
        ${SETTINGS_CONTROLLER_SRCS}
    )
    set_target_properties(test-settings-wifi-render PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_include_directories(test-settings-wifi-render PRIVATE include qt ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/ipcd/include)
    target_link_libraries(test-settings-wifi-render PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Quick
        Qt6::Qml
        Qt6::QuickControls2
        Qt6::DBus
        Qt6::Svg
        tinexus_common
        tinexus_warnings
        tinexus-guard
    )

    add_executable(test-about-live
        qt/test_about_live.cpp
        qt/SettingsBridge.cpp
        qt/SettingsAdaptor.cpp
        qt/SettingsAdaptor.hpp
        include/settings-ui/SettingsAdaptor.hpp
        WifiManager.cpp
        ${SETTINGS_CONTROLLER_SRCS}
    )
    set_target_properties(test-about-live PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_include_directories(test-about-live PRIVATE include qt ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/ipcd/include)
    target_link_libraries(test-about-live PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Quick
        Qt6::Qml
        Qt6::QuickControls2
        Qt6::DBus
        Qt6::Svg
        tinexus_common
        tinexus_warnings
        tinexus-guard
    )
    if(PAM_LIBRARY AND PAM_INCLUDE_DIR)
        foreach(_settings_tgt IN ITEMS tinexus-settings-ui test-settings-render test-settings-wifi-render test-about-live)
            if(TARGET ${_settings_tgt})
                target_link_libraries(${_settings_tgt} PRIVATE ${PAM_LIBRARY})
                target_compile_definitions(${_settings_tgt} PRIVATE TINEXUS_SETTINGS_HAS_PAM=1)
            endif()
        endforeach()
    endif()
    add_executable(test-settings-review-regressions
        ${CMAKE_SOURCE_DIR}/tests/unit/test_settings_review_regressions.cpp
    )
    set_target_properties(test-settings-review-regressions PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_compile_definitions(test-settings-review-regressions PRIVATE
        TINEXUS_SETTINGS_QML_DIR="${CMAKE_SOURCE_DIR}/src/settings-ui/qml"
    )
    target_link_libraries(test-settings-review-regressions PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::Qml
        Qt6::QuickControls2
        tinexus_warnings
    )
    add_test(NAME test_settings_review_regressions COMMAND test-settings-review-regressions)
    add_executable(test-settings-wallpaper-controller
        ${CMAKE_SOURCE_DIR}/tests/unit/test_settings_wallpaper_controller.cpp
        qt/controllers/PersonalizationController.cpp
        qt/controllers/PersonalizationController.hpp
    )
    set_target_properties(test-settings-wallpaper-controller PROPERTIES
        AUTOMOC ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    target_include_directories(test-settings-wallpaper-controller PRIVATE include qt ${CMAKE_SOURCE_DIR}/include)
    target_link_libraries(test-settings-wallpaper-controller PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        tinexus_common
        tinexus_warnings
    )
    add_test(NAME test-settings-wallpaper-controller COMMAND test-settings-wallpaper-controller)
endif()

# Wi-Fi backend contract tests (pure C++20 network logic)
add_executable(test-wifi-backend-contracts
    ${CMAKE_SOURCE_DIR}/tests/unit/test_wifi_backend_contracts.cpp
    WifiManager.cpp
)
target_include_directories(test-wifi-backend-contracts PRIVATE include)
target_link_libraries(test-wifi-backend-contracts PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus-guard
)
set_target_properties(test-wifi-backend-contracts PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# Pure C++20 atomic user management helper (zero Qt, zero /bin/sh)
add_executable(tinexus-user-admin
    UsersAdminHelper.cpp
)
target_include_directories(tinexus-user-admin PRIVATE include)
target_link_libraries(tinexus-user-admin PRIVATE
    tinexus_warnings
)
set_target_properties(tinexus-user-admin PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
install(TARGETS tinexus-user-admin RUNTIME DESTINATION bin)

# Zero-argument root helpers for polkit-gated update check and upgrade
add_executable(tinexus-apt-refresh
    AptRefreshHelper.cpp
)
target_link_libraries(tinexus-apt-refresh PRIVATE
    tinexus_warnings
)
set_target_properties(tinexus-apt-refresh PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
install(TARGETS tinexus-apt-refresh RUNTIME DESTINATION bin)

add_executable(tinexus-apt-upgrade
    AptUpgradeHelper.cpp
)
target_link_libraries(tinexus-apt-upgrade PRIVATE
    tinexus_warnings
)
set_target_properties(tinexus-apt-upgrade PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
install(TARGETS tinexus-apt-upgrade RUNTIME DESTINATION bin)

# Pure C++20 polkit-gated system proxy configuration helper (zero Qt, zero /bin/sh)
add_executable(tinexus-proxy-admin
    ProxyAdminHelper.cpp
)
target_include_directories(tinexus-proxy-admin PRIVATE include)
target_link_libraries(tinexus-proxy-admin PRIVATE
    tinexus_warnings
)
set_target_properties(tinexus-proxy-admin PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
install(TARGETS tinexus-proxy-admin RUNTIME DESTINATION bin)

add_executable(test-proxy-config
    ${CMAKE_SOURCE_DIR}/tests/unit/test_proxy_config.cpp
)
target_include_directories(test-proxy-config PRIVATE include)
target_link_libraries(test-proxy-config PRIVATE
    tinexus_warnings
)
set_target_properties(test-proxy-config PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
add_test(NAME test_proxy_config COMMAND test-proxy-config)
