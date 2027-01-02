# SPDX-License-Identifier: GPL-2.0-or-later
find_package(SQLite3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_SERVER wayland-server)
pkg_check_modules(WLROOTS IMPORTED_TARGET wlroots-0.19)
pkg_check_modules(XKBCOMMON IMPORTED_TARGET xkbcommon)
pkg_check_modules(PIXMAN IMPORTED_TARGET pixman-1)

option(TINEXUS_ENABLE_LEGACY_COMP_TESTS "Build retired compositor/panel harness tests (require live wlroots state or removed legacy modules)" OFF)

add_executable(unit_test_common
    unit/test_common.cpp
)

target_link_libraries(unit_test_common PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_common COMMAND unit_test_common)

add_executable(unit_test_graphics_probe
    unit/test_graphics_probe.cpp
)

target_link_libraries(unit_test_graphics_probe PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_graphics_probe COMMAND unit_test_graphics_probe)

add_executable(unit_test_resize_hit_test
    unit/test_resize_hit_test.cpp
)

target_include_directories(unit_test_resize_hit_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
)

target_link_libraries(unit_test_resize_hit_test PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_resize_hit_test COMMAND unit_test_resize_hit_test)

add_executable(unit_test_alttab_snapshot
    unit/test_alttab_snapshot.cpp
)

target_include_directories(unit_test_alttab_snapshot PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
)

target_link_libraries(unit_test_alttab_snapshot PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_alttab_snapshot COMMAND unit_test_alttab_snapshot)


add_executable(unit_test_wifi_contracts
    unit/test_wifi_backend_contracts.cpp
    ${CMAKE_SOURCE_DIR}/src/settings-ui/WifiManager.cpp
)

target_include_directories(unit_test_wifi_contracts PRIVATE
    ${CMAKE_SOURCE_DIR}/src/settings-ui/include
)

target_link_libraries(unit_test_wifi_contracts PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_wifi_contracts COMMAND unit_test_wifi_contracts)

add_executable(unit_test_wifi_connect_spec
    unit/test_wifi_connect_spec.cpp
)

target_link_libraries(unit_test_wifi_connect_spec PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_wifi_connect_spec COMMAND unit_test_wifi_connect_spec)

add_executable(unit_test_ki026_wifi_protocol
    unit/test_ki026_wifi_protocol.cpp
)

target_link_libraries(unit_test_ki026_wifi_protocol PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_ki026_wifi_protocol COMMAND unit_test_ki026_wifi_protocol)

add_executable(unit_test_lock_state_machine
    unit/test_lock_state_machine.cpp
)

target_include_directories(unit_test_lock_state_machine PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/include
)

target_link_libraries(unit_test_lock_state_machine PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_lock_state_machine COMMAND unit_test_lock_state_machine)

add_executable(unit_test_gesture_logic
    unit/test_gesture_logic.cpp
)

target_include_directories(unit_test_gesture_logic PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/include
)

target_link_libraries(unit_test_gesture_logic PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_gesture_logic COMMAND unit_test_gesture_logic)

add_executable(unit_test_desktop_actions
    unit/test_desktop_actions.cpp
)

target_link_libraries(unit_test_desktop_actions PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_desktop_actions COMMAND unit_test_desktop_actions)

add_executable(unit_test_lock_key_state
    unit/test_lock_key_state.cpp
)

target_link_libraries(unit_test_lock_key_state PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_lock_key_state COMMAND unit_test_lock_key_state)

add_executable(unit_test_splash_renderer
    unit/test_splash_renderer.cpp
)

target_link_libraries(unit_test_splash_renderer PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_splash_renderer COMMAND unit_test_splash_renderer)

add_executable(unit_test_display_config_store
    unit/test_display_config_store.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/display_config_store.cpp
)

target_include_directories(unit_test_display_config_store PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_link_libraries(unit_test_display_config_store PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_display_config_store COMMAND unit_test_display_config_store)

add_executable(unit_test_overview_spread_layout
    unit/test_overview_spread_layout.cpp
)

target_link_libraries(unit_test_overview_spread_layout PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_overview_spread_layout COMMAND unit_test_overview_spread_layout)

add_executable(unit_test_app_grid_order
    unit/test_app_grid_order.cpp
)

target_link_libraries(unit_test_app_grid_order PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_app_grid_order COMMAND unit_test_app_grid_order)

add_executable(unit_test_window_preview_shm
    unit/test_window_preview_shm.cpp
)

target_link_libraries(unit_test_window_preview_shm PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_window_preview_shm COMMAND unit_test_window_preview_shm)

add_executable(unit_test_wallpaper_fixes
    unit/test_wallpaper_fixes.cpp
    ${CMAKE_SOURCE_DIR}/src/wallpaper/wallpaper_provider.cpp
)
target_include_directories(unit_test_wallpaper_fixes PRIVATE
    ${CMAKE_SOURCE_DIR}/src/wallpaper/include
)
target_link_libraries(unit_test_wallpaper_fixes PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)
add_test(NAME unit_test_wallpaper_fixes COMMAND unit_test_wallpaper_fixes)

add_executable(integration_test_ipcd_display_routing
    integration/test_ipcd_display_routing.cpp
)

target_include_directories(integration_test_ipcd_display_routing PRIVATE
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_link_libraries(integration_test_ipcd_display_routing PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

add_dependencies(integration_test_ipcd_display_routing tinexus-ipcd)
add_test(NAME integration_test_ipcd_display_routing
         COMMAND integration_test_ipcd_display_routing $<TARGET_FILE:tinexus-ipcd>)

add_executable(integration_test_ipcd_reply_routing
    integration/test_ipcd_reply_routing.cpp
)

target_include_directories(integration_test_ipcd_reply_routing PRIVATE
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_link_libraries(integration_test_ipcd_reply_routing PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

add_dependencies(integration_test_ipcd_reply_routing tinexus-ipcd)
add_test(NAME integration_test_ipcd_reply_routing
         COMMAND integration_test_ipcd_reply_routing $<TARGET_FILE:tinexus-ipcd>)

add_executable(unit_test_attempt_limiter
    unit/test_attempt_limiter.cpp
)

target_include_directories(unit_test_attempt_limiter PRIVATE
    ${CMAKE_SOURCE_DIR}/src/lock
)

target_link_libraries(unit_test_attempt_limiter PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_attempt_limiter COMMAND unit_test_attempt_limiter)

add_executable(unit_test_searchd
    unit/test_searchd.cpp
    ${CMAKE_SOURCE_DIR}/src/indexer/desktop_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/indexer/ram_snapshot.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/normalizer.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/intent_detector.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/cache.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/ranking_pipeline.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/provider_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/providers/app_provider.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/providers/calculator_provider.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/providers/system_provider.cpp
    ${CMAKE_SOURCE_DIR}/src/searchd/session.cpp
)

target_include_directories(unit_test_searchd PRIVATE
    ${CMAKE_SOURCE_DIR}/src/indexer/include
    ${CMAKE_SOURCE_DIR}/src/searchd/include
)

target_link_libraries(unit_test_searchd PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    SQLite::SQLite3
)

add_test(NAME unit_test_searchd COMMAND unit_test_searchd)

add_executable(unit_test_serviced
    unit/test_serviced.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/daemon_spec.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/dep_graph.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/event_journal.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/heartbeat_watchdog.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/process_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/install_handler.cpp
)

target_include_directories(unit_test_serviced PRIVATE
    ${CMAKE_SOURCE_DIR}/src/serviced/include
    ${CMAKE_SOURCE_DIR}/src/guard/include
)

target_link_libraries(unit_test_serviced PRIVATE
    tinexus-guard
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_serviced COMMAND unit_test_serviced)

add_executable(unit_test_shortcut_engine
    unit/test_shortcut_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/shortcut_engine.cpp
)

target_include_directories(unit_test_shortcut_engine PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
)

target_link_libraries(unit_test_shortcut_engine PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_shortcut_engine COMMAND unit_test_shortcut_engine)

add_executable(unit_test_workspace_manager
    unit/test_workspace_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/workspace_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_manager.cpp
)

target_include_directories(unit_test_workspace_manager PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/include
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
)

target_compile_definitions(unit_test_workspace_manager PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(unit_test_workspace_manager PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    ${WAYLAND_SERVER_LIBRARIES}
    PkgConfig::WLROOTS
    PkgConfig::PIXMAN
)

add_test(NAME unit_test_workspace_manager COMMAND unit_test_workspace_manager)

add_executable(unit_test_output_frame_state
    unit/test_output_frame_state.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/frame_scheduler.cpp
)

target_include_directories(unit_test_output_frame_state PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
    ${CMAKE_SOURCE_DIR}/src/comp/render/include
)

target_compile_definitions(unit_test_output_frame_state PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(unit_test_output_frame_state PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    ${WAYLAND_SERVER_LIBRARIES}
    PkgConfig::WLROOTS
    PkgConfig::PIXMAN
)

add_test(NAME unit_test_output_frame_state COMMAND unit_test_output_frame_state)

add_executable(unit_test_deferred_output_config
    unit/test_deferred_output_config.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/display_config_store.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/frame_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/blur_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/workspace_manager.cpp
)

target_include_directories(unit_test_deferred_output_config PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/include
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
    ${CMAKE_SOURCE_DIR}/src/comp/render/include
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/include
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_compile_definitions(unit_test_deferred_output_config PRIVATE
    WLR_USE_UNSTABLE=1
    TINEXUS_HAS_CONFIG_APPLIED_HOOK=1
)

target_link_libraries(unit_test_deferred_output_config PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    tinexus_protocols
    ${WAYLAND_SERVER_LIBRARIES}
    PkgConfig::WLROOTS
    PkgConfig::PIXMAN
    EGL
    GLESv2
)

add_test(NAME unit_test_deferred_output_config COMMAND unit_test_deferred_output_config)

if(TINEXUS_ENABLE_LEGACY_COMP_TESTS)
add_executable(unit_test_comp
    unit/test_comp.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/global_registry.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/surface_tree.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/backend/backend.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/renderer.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/render_surface.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/pixman_renderer.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/damage_tracker.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/xdg_toplevel_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_graph.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/keymap_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/interaction_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/seat_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/cursor/cursor_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_rules.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/focus/focus_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/workspace_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/shell/shell_state.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/frame_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/shortcut_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_manager.cpp
)

target_include_directories(unit_test_comp PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/server/include
    ${CMAKE_SOURCE_DIR}/src/comp/backend/include
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/include
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
    ${CMAKE_SOURCE_DIR}/src/comp/cursor/include
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/focus/include
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/include
    ${CMAKE_SOURCE_DIR}/src/comp/shell/include
    ${CMAKE_SOURCE_DIR}/src/comp/render/include
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
)

target_compile_definitions(unit_test_comp PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(unit_test_comp PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    tinexus_protocols
    PkgConfig::WAYLAND_SERVER
    PkgConfig::WLROOTS
    PkgConfig::XKBCOMMON
    PkgConfig::PIXMAN
)

add_test(NAME unit_test_comp COMMAND unit_test_comp)

add_executable(unit_test_launcher
    unit/test_launcher.cpp
    ${CMAKE_SOURCE_DIR}/src/launcher/theme_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/launcher/search_model.cpp
    ${CMAKE_SOURCE_DIR}/src/launcher/ipc_client.cpp
    ${CMAKE_SOURCE_DIR}/src/launcher/launcher_controller.cpp
)

target_include_directories(unit_test_launcher PRIVATE
    ${CMAKE_SOURCE_DIR}/src/launcher/include
)

target_link_libraries(unit_test_launcher PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_launcher COMMAND unit_test_launcher)
endif()

add_executable(unit_test_sdk
    unit/test_sdk.cpp
)

target_link_libraries(unit_test_sdk PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_sdk COMMAND unit_test_sdk)

add_executable(unit_test_guard
    unit/test_guard.cpp
)

target_include_directories(unit_test_guard PRIVATE
    ${CMAKE_SOURCE_DIR}/src/guard/include
)

target_link_libraries(unit_test_guard PRIVATE
    tinexus-guard
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_guard COMMAND unit_test_guard)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(
        NAME unit_test_flash_usb
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_flash_usb.py
    )
endif()

add_executable(integration_test_runtime
    integration/test_runtime_integration.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/daemon_spec.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/dep_graph.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/event_journal.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/heartbeat_watchdog.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/process_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/serviced/launch_authority.cpp
)

target_include_directories(integration_test_runtime PRIVATE
    ${CMAKE_SOURCE_DIR}/src/serviced/include
    ${CMAKE_SOURCE_DIR}/src/guard/include
)

target_link_libraries(integration_test_runtime PRIVATE
    tinexus-guard
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_runtime COMMAND integration_test_runtime)

add_executable(integration_test_wayland
    integration/test_wayland_server.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_manager.cpp
)

target_include_directories(integration_test_wayland PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
)

target_link_libraries(integration_test_wayland PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_wayland COMMAND integration_test_wayland)

add_executable(integration_test_alpha_stress
    integration/test_alpha_stress.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_rules.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/focus/focus_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_manager.cpp
)

target_include_directories(integration_test_alpha_stress PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/focus/include
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
    ${WLROOTS_INCLUDE_DIRS}
)

target_compile_definitions(integration_test_alpha_stress PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(integration_test_alpha_stress PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    PkgConfig::WLROOTS
    PkgConfig::XKBCOMMON
    PkgConfig::PIXMAN
    ${WAYLAND_SERVER_LIBRARIES}
)

add_test(NAME integration_test_alpha_stress COMMAND integration_test_alpha_stress)

add_executable(integration_test_session
    integration/test_session_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/session/env_bootstrap.cpp
    ${CMAKE_SOURCE_DIR}/src/session/autostart_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/session/session_manager.cpp
)

target_include_directories(integration_test_session PRIVATE
    ${CMAKE_SOURCE_DIR}/src/session/include
)

target_link_libraries(integration_test_session PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_session COMMAND integration_test_session)

add_executable(integration_test_files
    integration/test_tinexus_files.cpp
    ${CMAKE_SOURCE_DIR}/src/files/file_model.cpp
    ${CMAKE_SOURCE_DIR}/src/files/column_view_model.cpp
    ${CMAKE_SOURCE_DIR}/src/files/trash_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/files/file_operations.cpp
)

target_include_directories(integration_test_files PRIVATE
    ${CMAKE_SOURCE_DIR}/src/files/include
)

target_link_libraries(integration_test_files PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_files COMMAND integration_test_files)

add_executable(integration_test_settings
    integration/test_settings_daemon.cpp
    ${CMAKE_SOURCE_DIR}/src/settings/config_store.cpp
    ${CMAKE_SOURCE_DIR}/src/settings/schema_validator.cpp
    ${CMAKE_SOURCE_DIR}/src/settings/settings_daemon.cpp
)

target_include_directories(integration_test_settings PRIVATE
    ${CMAKE_SOURCE_DIR}/src/settings/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)

target_link_libraries(integration_test_settings PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_settings COMMAND integration_test_settings)

add_executable(unit_test_settings_roundtrip
    unit/test_settings_roundtrip.cpp
    ${CMAKE_SOURCE_DIR}/src/settings/config_store.cpp
)

target_include_directories(unit_test_settings_roundtrip PRIVATE
    ${CMAKE_SOURCE_DIR}/src/settings/include
)

target_compile_definitions(unit_test_settings_roundtrip PRIVATE
    TINEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

target_link_libraries(unit_test_settings_roundtrip PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_settings_roundtrip COMMAND unit_test_settings_roundtrip)

add_executable(unit_test_polkit_caller_verifier
    unit/test_polkit_caller_verifier.cpp
    ${CMAKE_SOURCE_DIR}/src/polkit-agent/PolkitCallerVerifier.cpp
)

target_include_directories(unit_test_polkit_caller_verifier PRIVATE
    ${CMAKE_SOURCE_DIR}/src/polkit-agent
)

target_link_libraries(unit_test_polkit_caller_verifier PRIVATE
    Qt6::Core
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME unit_test_polkit_caller_verifier COMMAND unit_test_polkit_caller_verifier)

add_executable(test_polkit_dialog_render
    unit/test_polkit_dialog_render.cpp
)

set_target_properties(test_polkit_dialog_render PROPERTIES AUTOMOC ON)

target_include_directories(test_polkit_dialog_render PRIVATE
    ${CMAKE_SOURCE_DIR}/src/polkit-agent
)

target_compile_definitions(test_polkit_dialog_render PRIVATE
    TINEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    TINEXUS_STATUS_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/status"
)

target_link_libraries(test_polkit_dialog_render PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME test_polkit_dialog_render COMMAND test_polkit_dialog_render)

add_executable(integration_test_notifications
    integration/test_notifications.cpp
    ${CMAKE_SOURCE_DIR}/src/notifications/notification_item.cpp
    ${CMAKE_SOURCE_DIR}/src/notifications/dnd_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/notifications/notification_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/notifications/notification_server.cpp
)

target_include_directories(integration_test_notifications PRIVATE
    ${CMAKE_SOURCE_DIR}/src/notifications/include
)

target_link_libraries(integration_test_notifications PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_notifications COMMAND integration_test_notifications)


add_executable(integration_test_terminal
    integration/test_terminal.cpp
    ${CMAKE_SOURCE_DIR}/src/terminal/pty_process.cpp
    ${CMAKE_SOURCE_DIR}/src/terminal/ansi_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/terminal/terminal_buffer.cpp
    ${CMAKE_SOURCE_DIR}/src/terminal/terminal_renderer.cpp
)

target_include_directories(integration_test_terminal PRIVATE
    ${CMAKE_SOURCE_DIR}/src/terminal/include
)

target_link_libraries(integration_test_terminal PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_terminal COMMAND integration_test_terminal)

add_executable(integration_test_monitor
    integration/test_monitor.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/metrics_snapshot.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/cpu_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/memory_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/disk_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/network_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/power_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/gpu_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/process_tree.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/process_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/monitor/resource_monitor.cpp
)

target_include_directories(integration_test_monitor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/monitor/include
)

target_link_libraries(integration_test_monitor PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_monitor COMMAND integration_test_monitor)


# NOTE: integration_test_wayland_session requires the full compositor stack including
# generated Wayland protocol headers (${CMAKE_BINARY_DIR}/protocols) which are only
# available as part of the tinexus-comp CMake target. tinexus-comp itself validates
# the compositor builds. Re-enabling requires linking against the compositor object library.
if(TINEXUS_ENABLE_LEGACY_COMP_TESTS)
add_executable(integration_test_wayland_session
    integration/test_wayland_session.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/server.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/global_registry.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/surface_tree.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/backend/backend.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/backend/wlroots_backend.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/renderer.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/render_surface.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/pixman_renderer.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/damage_tracker.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/xdg_toplevel_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_graph.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/layer_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/MinimizeAnimation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/RestoreAnimation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/keymap_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/interaction_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/seat_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/cursor/cursor_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_rules.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/focus/focus_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/workspace_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/shell/shell_state.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/frame_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/shortcut_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_manager.cpp
)

target_include_directories(integration_test_wayland_session PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/server/include
    ${CMAKE_SOURCE_DIR}/src/comp/backend/include
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/include
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
    ${CMAKE_SOURCE_DIR}/src/comp/cursor/include
    ${CMAKE_SOURCE_DIR}/src/comp/focus/include
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/include
    ${CMAKE_SOURCE_DIR}/src/comp/shell/include
    ${CMAKE_SOURCE_DIR}/src/comp/render/include
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
    ${CMAKE_BINARY_DIR}/protocols
    ${WAYLAND_SERVER_INCLUDE_DIRS}
    ${WLROOTS_INCLUDE_DIRS}
    ${PIXMAN_INCLUDE_DIRS}
)

target_compile_definitions(integration_test_wayland_session PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(integration_test_wayland_session PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    ${WAYLAND_SERVER_LIBRARIES}
    PkgConfig::WLROOTS
    PkgConfig::XKBCOMMON
    PkgConfig::PIXMAN
)

add_test(NAME integration_test_wayland_session COMMAND integration_test_wayland_session)
endif() # full compositor stack — requires ${CMAKE_BINARY_DIR}/protocols generated headers

# Milestone v0.2.1 Surface Protocol Validation Test Suites
add_executable(integration_test_surface_lifecycle
    integration/test_surface_lifecycle.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_state.cpp
)

target_include_directories(integration_test_surface_lifecycle PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
)

target_link_libraries(integration_test_surface_lifecycle PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_surface_lifecycle COMMAND integration_test_surface_lifecycle)

add_executable(integration_test_configure_serial
    integration/test_configure_serial.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/configure_serial.cpp
)

target_include_directories(integration_test_configure_serial PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
)

target_link_libraries(integration_test_configure_serial PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_configure_serial COMMAND integration_test_configure_serial)

add_executable(integration_test_buffer_commit
    integration/test_buffer_commit.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_state.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/buffer_manager.cpp
)

target_include_directories(integration_test_buffer_commit PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
)

target_link_libraries(integration_test_buffer_commit PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_buffer_commit COMMAND integration_test_buffer_commit)

add_executable(integration_test_frame_callback
    integration/test_frame_callback.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/frame_callback.cpp
)

target_include_directories(integration_test_frame_callback PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
)

target_link_libraries(integration_test_frame_callback PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_frame_callback COMMAND integration_test_frame_callback)

add_executable(integration_test_resource_cleanup
    integration/test_resource_cleanup.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_state.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/resource_cleanup.cpp
)

target_include_directories(integration_test_resource_cleanup PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
)

target_link_libraries(integration_test_resource_cleanup PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_resource_cleanup COMMAND integration_test_resource_cleanup)

# NOTE: integration_test_first_client requires the full compositor stack. See wayland_session note.
if(TINEXUS_ENABLE_LEGACY_COMP_TESTS)
add_executable(integration_test_first_client
    integration/test_first_client.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/server.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/global_registry.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/surface_tree.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/backend/backend.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/backend/wlroots_backend.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/renderer.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/render_surface.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/pixman_renderer.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/damage_tracker.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/xdg_toplevel_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_graph.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/layer_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/MinimizeAnimation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/RestoreAnimation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/keymap_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/interaction_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/seat_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_state.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/configure_serial.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/buffer_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/frame_callback.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/resource_cleanup.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/xdg_shell_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/cursor/cursor_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_rules.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/focus/focus_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/workspace_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/shell/shell_state.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/frame_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/shortcut_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_manager.cpp
)

target_include_directories(integration_test_first_client PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/server/include
    ${CMAKE_SOURCE_DIR}/src/comp/backend/include
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/include
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
    ${CMAKE_SOURCE_DIR}/src/comp/cursor/include
    ${CMAKE_SOURCE_DIR}/src/comp/focus/include
    ${CMAKE_SOURCE_DIR}/src/comp/workspace/include
    ${CMAKE_SOURCE_DIR}/src/comp/shell/include
    ${CMAKE_SOURCE_DIR}/src/comp/render/include
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
    ${WAYLAND_SERVER_INCLUDE_DIRS}
    ${WLROOTS_INCLUDE_DIRS}
    ${PIXMAN_INCLUDE_DIRS}
)

target_compile_definitions(integration_test_first_client PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(integration_test_first_client PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    ${WAYLAND_SERVER_LIBRARIES}
    PkgConfig::WLROOTS
    PkgConfig::XKBCOMMON
    PkgConfig::PIXMAN
)

add_test(NAME integration_test_first_client COMMAND integration_test_first_client)
endif() # full compositor stack

# Milestone v0.3.0 Input Subsystem & Live Window Interactivity Test Suites
# NOTE: integration_test_input_seat and integration_test_keyboard_focus require a live
# wlr_seat* (SeatManager is now a singleton with private ctor; bind_seat takes wlr_seat*).
# These tests are integration tests that require the full compositor to be running.
if(TINEXUS_ENABLE_LEGACY_COMP_TESTS)
add_executable(integration_test_input_seat
    integration/test_input_seat.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/keymap_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/interaction_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/seat_manager.cpp
)

target_include_directories(integration_test_input_seat PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
    ${WLROOTS_INCLUDE_DIRS}
)

target_compile_definitions(integration_test_input_seat PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(integration_test_input_seat PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    PkgConfig::WLROOTS
    PkgConfig::XKBCOMMON
)

add_test(NAME integration_test_input_seat COMMAND integration_test_input_seat)

add_executable(integration_test_keyboard_focus
    integration/test_keyboard_focus.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/keymap_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/interaction_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/seat_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/focus/focus_manager.cpp
)

target_include_directories(integration_test_keyboard_focus PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
    ${CMAKE_SOURCE_DIR}/src/comp/focus/include
    ${WLROOTS_INCLUDE_DIRS}
)

target_compile_definitions(integration_test_keyboard_focus PRIVATE WLR_USE_UNSTABLE=1)

target_link_libraries(integration_test_keyboard_focus PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    PkgConfig::WLROOTS
    PkgConfig::XKBCOMMON
)

add_test(NAME integration_test_keyboard_focus COMMAND integration_test_keyboard_focus)
endif() # requires live wlr_seat*

# NOTE: pointer_focus and interactive_window also require live compositor state.
if(TINEXUS_ENABLE_LEGACY_COMP_TESTS)
add_executable(integration_test_pointer_focus
    integration/test_pointer_focus.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/keymap_engine.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/interaction_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/seat_manager.cpp
)

target_include_directories(integration_test_pointer_focus PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
)

target_link_libraries(integration_test_pointer_focus PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_pointer_focus COMMAND integration_test_pointer_focus)

add_executable(integration_test_interactive_window
    integration/test_interactive_window.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/interaction_controller.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/window_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/xdg_toplevel_node.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/window/scene_graph.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/render_surface.cpp
)

target_include_directories(integration_test_interactive_window PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/input/include
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/renderer/include
)

target_link_libraries(integration_test_interactive_window PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME integration_test_interactive_window COMMAND integration_test_interactive_window)
endif()

# Protocol & Surface Lifecycle Smoke Suites
add_executable(smoke_protocol_dispatch
    smoke/protocol/test_smoke_protocol_dispatch.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/server/protocol_dispatcher.cpp
)

target_include_directories(smoke_protocol_dispatch PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/server/include
    ${WAYLAND_SERVER_INCLUDE_DIRS}
)

target_link_libraries(smoke_protocol_dispatch PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    ${WAYLAND_SERVER_LIBRARIES}
)

add_test(NAME smoke_protocol_dispatch COMMAND smoke_protocol_dispatch)

add_executable(smoke_surface_lifecycle
    smoke/lifecycle/test_smoke_surface_lifecycle.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/surface_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/layer_shell_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/exclusive_zone_calculator.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_manager.cpp
)

target_include_directories(smoke_surface_lifecycle PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
)

target_link_libraries(smoke_surface_lifecycle PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_surface_lifecycle COMMAND smoke_surface_lifecycle)

# Render & Output Damage Smoke Suites
add_executable(smoke_damage_tracker
    smoke/render/test_smoke_damage_tracker.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/render/damage_tracker.cpp
)

target_include_directories(smoke_damage_tracker PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/render/include
)

target_link_libraries(smoke_damage_tracker PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_damage_tracker COMMAND smoke_damage_tracker)

add_executable(smoke_output_layout
    smoke/output/test_smoke_output_layout.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_layout.cpp
)

target_include_directories(smoke_output_layout PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
)

target_link_libraries(smoke_output_layout PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_output_layout COMMAND smoke_output_layout)

# Multi-Output & Panel Exclusive-Zone Smoke Test Suites (retired pre-LayerShell panel targets)
if(TINEXUS_ENABLE_LEGACY_COMP_TESTS)
add_executable(smoke_multi_output
    smoke/output/test_smoke_multi_output.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_layout.cpp
    ${CMAKE_SOURCE_DIR}/src/wallpaper/wallpaper_provider.cpp
    ${CMAKE_SOURCE_DIR}/src/panel/panel_bar.cpp
)

target_include_directories(smoke_multi_output PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
    ${CMAKE_SOURCE_DIR}/src/wallpaper/include
    ${CMAKE_SOURCE_DIR}/src/panel/include
)

target_link_libraries(smoke_multi_output PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_multi_output COMMAND smoke_multi_output)

add_executable(smoke_panel_exclusive
    smoke/surface/test_smoke_panel_exclusive.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/surface/exclusive_zone_calculator.cpp
    ${CMAKE_SOURCE_DIR}/src/panel/panel_bar.cpp
)

target_include_directories(smoke_panel_exclusive PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/surface/include
    ${CMAKE_SOURCE_DIR}/src/panel/include
)

target_link_libraries(smoke_panel_exclusive PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_panel_exclusive COMMAND smoke_panel_exclusive)
endif()


# Milestone v0.5.0 Session Smoke Test Suites
add_executable(smoke_session_bootstrap
    smoke/session/test_smoke_session_bootstrap.cpp
    ${CMAKE_SOURCE_DIR}/src/session/session_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/session/env_bootstrap.cpp
)

target_include_directories(smoke_session_bootstrap PRIVATE
    ${CMAKE_SOURCE_DIR}/src/session/include
)

target_link_libraries(smoke_session_bootstrap PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_session_bootstrap COMMAND smoke_session_bootstrap)

add_executable(smoke_multiple_sessions
    smoke/session/test_smoke_multiple_sessions.cpp
    ${CMAKE_SOURCE_DIR}/src/session/session_manager.cpp
)

target_include_directories(smoke_multiple_sessions PRIVATE
    ${CMAKE_SOURCE_DIR}/src/session/include
)

target_link_libraries(smoke_multiple_sessions PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_multiple_sessions COMMAND smoke_multiple_sessions)

add_executable(smoke_daemon_restart
    smoke/session/test_smoke_daemon_restart.cpp
    ${CMAKE_SOURCE_DIR}/src/session/session_manager.cpp
)

target_include_directories(smoke_daemon_restart PRIVATE
    ${CMAKE_SOURCE_DIR}/src/session/include
)

target_link_libraries(smoke_daemon_restart PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_daemon_restart COMMAND smoke_daemon_restart)

add_executable(smoke_autostart_order
    smoke/session/test_smoke_autostart_order.cpp
    ${CMAKE_SOURCE_DIR}/src/session/autostart_parser.cpp
)

target_include_directories(smoke_autostart_order PRIVATE
    ${CMAKE_SOURCE_DIR}/src/session/include
)

target_link_libraries(smoke_autostart_order PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_autostart_order COMMAND smoke_autostart_order)

add_executable(smoke_output_persistence
    smoke/output/test_smoke_output_persistence.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/output/output_layout.cpp
)

target_include_directories(smoke_output_persistence PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/output/include
)

target_link_libraries(smoke_output_persistence PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

add_test(NAME smoke_output_persistence COMMAND smoke_output_persistence)

# Milestone v0.6CD Hardware Discovery Smoke Test Suite
add_executable(smoke_udev_hotplug
    smoke/input/test_smoke_udev_hotplug.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/input/udev_monitor.cpp
)
target_include_directories(smoke_udev_hotplug PRIVATE ${CMAKE_SOURCE_DIR}/src/comp/input/include)
target_link_libraries(smoke_udev_hotplug PRIVATE tinexus_common tinexus_warnings tinexus_sanitizers)
add_test(NAME smoke_udev_hotplug COMMAND smoke_udev_hotplug)

add_executable(test_window_state_machine unit/test_window_state_machine.cpp)
target_include_directories(test_window_state_machine PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/common/include
)
target_link_libraries(test_window_state_machine PRIVATE tinexus_common tinexus_warnings)
add_test(NAME test_window_state_machine COMMAND test_window_state_machine)

add_executable(test_memory_safety_during_anim unit/test_memory_safety_during_anim.cpp)
target_include_directories(test_memory_safety_during_anim PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/common/include
)
target_link_libraries(test_memory_safety_during_anim PRIVATE tinexus_common tinexus_warnings)
add_test(NAME test_memory_safety_during_anim COMMAND test_memory_safety_during_anim)

add_executable(unit_test_animation_manager
    unit/test_animation_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation.cpp
)
target_include_directories(unit_test_animation_manager PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/common/include
)
target_link_libraries(unit_test_animation_manager PRIVATE tinexus_common tinexus_warnings)
add_test(NAME unit_test_animation_manager COMMAND unit_test_animation_manager)

add_executable(unit_test_diffusion_geometry
    unit/test_diffusion_geometry.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/comp/animation/animation.cpp
)
target_include_directories(unit_test_diffusion_geometry PRIVATE
    ${CMAKE_SOURCE_DIR}/src/comp/animation/include
    ${CMAKE_SOURCE_DIR}/src/comp/window/include
    ${CMAKE_SOURCE_DIR}/src/common/include
)
target_link_libraries(unit_test_diffusion_geometry PRIVATE tinexus_common tinexus_warnings)
add_test(NAME unit_test_diffusion_geometry COMMAND unit_test_diffusion_geometry)

add_executable(unit_test_clipd
    unit/test_clipd.cpp
    ${CMAKE_SOURCE_DIR}/src/clipd/clipboard_history.cpp
)
target_include_directories(unit_test_clipd PRIVATE
    ${CMAKE_SOURCE_DIR}/src/clipd/include
    ${CMAKE_SOURCE_DIR}/src/common/include
)
target_link_libraries(unit_test_clipd PRIVATE tinexus_common tinexus_warnings tinexus_sanitizers)
add_test(NAME unit_test_clipd COMMAND unit_test_clipd)

add_executable(unit_test_calc
    unit/test_calc.cpp
    ${CMAKE_SOURCE_DIR}/src/calc/CalcEngine.cpp
)
target_include_directories(unit_test_calc PRIVATE
    ${CMAKE_SOURCE_DIR}/src/calc
)
target_link_libraries(unit_test_calc PRIVATE tinexus_warnings tinexus_sanitizers)
add_test(NAME unit_test_calc COMMAND unit_test_calc)

if(TINEXUS_BUILD_QT_APPS)
    message(STATUS "Qt6 apps/tests enabled (TINEXUS_BUILD_QT_APPS=ON)")
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick QuickControls2)
    add_subdirectory(qt6_popup_test)
endif()

find_package(Qt6 QUIET COMPONENTS Core Gui Quick Widgets Svg DBus)
pkg_check_modules(VTERM_TEST QUIET IMPORTED_TARGET vterm)
if(Qt6_FOUND AND Qt6Widgets_FOUND AND Qt6Svg_FOUND AND Qt6DBus_FOUND AND VTERM_TEST_FOUND)
    set(CMAKE_AUTOMOC ON)
    add_executable(unit_test_qt_app_fixes
        unit/test_qt_app_fixes.cpp
        ${CMAKE_SOURCE_DIR}/src/editor/EditorBridge.cpp
        ${CMAKE_SOURCE_DIR}/src/editor/EditorBridge.hpp
        ${CMAKE_SOURCE_DIR}/src/photos/PhotosBridge.cpp
        ${CMAKE_SOURCE_DIR}/src/photos/PhotosBridge.hpp
        ${CMAKE_SOURCE_DIR}/src/terminal/TerminalBridge.cpp
        ${CMAKE_SOURCE_DIR}/src/terminal/TerminalBridge.hpp
        ${CMAKE_SOURCE_DIR}/src/terminal/TerminalEmulator.cpp
        ${CMAKE_SOURCE_DIR}/src/terminal/pty_process.cpp
    )
    target_include_directories(unit_test_qt_app_fixes PRIVATE
        ${CMAKE_SOURCE_DIR}/src/editor
        ${CMAKE_SOURCE_DIR}/src/photos
        ${CMAKE_SOURCE_DIR}/src/terminal
        ${CMAKE_SOURCE_DIR}/src/terminal/include
        ${CMAKE_SOURCE_DIR}/src/files/include
        ${CMAKE_SOURCE_DIR}/src/shell
        ${CMAKE_SOURCE_DIR}/src/common/include
    )
    target_link_libraries(unit_test_qt_app_fixes PRIVATE
        tinexus_files_core
        tinexus_common
        tinexus_warnings
        tinexus_sanitizers
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::Widgets
        Qt6::Svg
        Qt6::DBus
        PkgConfig::VTERM_TEST
    )
    add_test(NAME unit_test_qt_app_fixes COMMAND unit_test_qt_app_fixes)

    add_executable(unit_test_editor_recovery
        unit/test_editor_recovery.cpp
        ${CMAKE_SOURCE_DIR}/src/editor/EditorBridge.cpp
        ${CMAKE_SOURCE_DIR}/src/editor/EditorBridge.hpp
        ${CMAKE_SOURCE_DIR}/src/editor/EditorRecoveryStore.hpp
    )
    target_include_directories(unit_test_editor_recovery PRIVATE
        ${CMAKE_SOURCE_DIR}/src/editor
        ${CMAKE_SOURCE_DIR}/src/common/include
    )
    target_link_libraries(unit_test_editor_recovery PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::DBus
        tinexus_common
        tinexus_warnings
        tinexus_sanitizers
    )
    add_test(NAME unit_test_editor_recovery COMMAND unit_test_editor_recovery)
endif()

add_executable(unit_test_shutdown_inhibitor
    unit/test_shutdown_inhibitor.cpp
    ${CMAKE_SOURCE_DIR}/src/session/shutdown_inhibitor.cpp
)
target_include_directories(unit_test_shutdown_inhibitor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/session/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
    ${CMAKE_SOURCE_DIR}/src/common/include
)
target_link_libraries(unit_test_shutdown_inhibitor PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    systemd
)
add_test(NAME unit_test_shutdown_inhibitor COMMAND unit_test_shutdown_inhibitor)
add_test(NAME unit_test_installer_live_only
    COMMAND sh "${CMAKE_SOURCE_DIR}/tests/unit/test_installer_live_only.sh" "${CMAKE_SOURCE_DIR}")

# ── Shell Integration Suite ──────────────────────────────────────────────────────
# test-shell-integration: validates all blockers for tinexus-shell, tinexus-dock,
# tinexus-launcher Qt6 migration in one combined proof-of-concept harness.
# Does NOT require TINEXUS_BUILD_QT_APPS — runs standalone with Qt6 Core/Gui/Quick.
# Requires Qt6 to be present on the build host.
find_package(Qt6 QUIET COMPONENTS Core Gui Quick Qml WaylandClient)
if(Qt6_FOUND AND Qt6Qml_FOUND)
    add_executable(unit_test_polkit_rules
        unit/test_polkit_rules.cpp
    )
    target_compile_definitions(unit_test_polkit_rules PRIVATE
        TINEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(unit_test_polkit_rules PRIVATE
        tinexus_warnings
        tinexus_sanitizers
        Qt6::Core
        Qt6::Qml
    )
    add_test(NAME unit_test_polkit_rules COMMAND unit_test_polkit_rules)

    add_executable(unit_test_supervisor_policy
        unit/test_supervisor_policy.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/daemon_spec.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/dep_graph.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/event_journal.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/heartbeat_watchdog.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/process_manager.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/launch_authority.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/logind_mimic.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/power_profile_service.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/runtime_socket.cpp
    )
    target_include_directories(unit_test_supervisor_policy PRIVATE
        ${CMAKE_SOURCE_DIR}/src/serviced/include
        ${CMAKE_SOURCE_DIR}/src/guard/include
    )
    target_compile_definitions(unit_test_supervisor_policy PRIVATE
        TINEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(unit_test_supervisor_policy PRIVATE
        tinexus_common
        tinexus-guard
        tinexus_warnings
        tinexus_sanitizers
        Qt6::Core
    )
    add_test(NAME unit_test_supervisor_policy COMMAND unit_test_supervisor_policy)

    add_executable(unit_test_serviced_sigchld_loop
        unit/test_serviced_sigchld_loop.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/daemon_spec.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/dep_graph.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/event_journal.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/heartbeat_watchdog.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/process_manager.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/launch_authority.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/logind_mimic.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/power_profile_service.cpp
        ${CMAKE_SOURCE_DIR}/src/serviced/runtime_socket.cpp
    )
    target_include_directories(unit_test_serviced_sigchld_loop PRIVATE
        ${CMAKE_SOURCE_DIR}/src/serviced/include
        ${CMAKE_SOURCE_DIR}/src/guard/include
    )
    target_link_libraries(unit_test_serviced_sigchld_loop PRIVATE
        tinexus_common
        tinexus-guard
        tinexus_warnings
        tinexus_sanitizers
    )
    add_test(NAME unit_test_serviced_sigchld_loop COMMAND unit_test_serviced_sigchld_loop)

    add_executable(unit_test_comp_ctl_lock_confirm
        unit/test_comp_ctl_lock_confirm.cpp
    )
    target_link_libraries(unit_test_comp_ctl_lock_confirm PRIVATE
        tinexus_common
        tinexus_warnings
        tinexus_sanitizers
    )
    add_test(NAME unit_test_comp_ctl_lock_confirm COMMAND unit_test_comp_ctl_lock_confirm)
endif()

if(Qt6_FOUND AND Qt6Gui_FOUND AND Qt6Quick_FOUND)
    find_package(Qt6 QUIET COMPONENTS Test Widgets Svg DBus)
    if(Qt6Test_FOUND AND Qt6Widgets_FOUND AND Qt6Svg_FOUND AND Qt6DBus_FOUND)
        add_executable(unit_test_apps_and_chooser
            unit/test_apps_and_chooser.cpp
            ${CMAKE_SOURCE_DIR}/src/calc/CalcEngine.cpp
            ${CMAKE_SOURCE_DIR}/src/calc/CalcBridge.cpp
            ${CMAKE_SOURCE_DIR}/src/calc/CalcBridge.hpp
            ${CMAKE_SOURCE_DIR}/src/editor/EditorBridge.cpp
            ${CMAKE_SOURCE_DIR}/src/editor/EditorBridge.hpp
            ${CMAKE_SOURCE_DIR}/src/photos/PhotosBridge.cpp
            ${CMAKE_SOURCE_DIR}/src/photos/PhotosBridge.hpp
        )
        set_target_properties(unit_test_apps_and_chooser PROPERTIES AUTOMOC ON)
        target_include_directories(unit_test_apps_and_chooser PRIVATE
            ${CMAKE_SOURCE_DIR}/src/calc
            ${CMAKE_SOURCE_DIR}/src/editor
            ${CMAKE_SOURCE_DIR}/src/photos
            ${CMAKE_SOURCE_DIR}/src/portal-chooser
            ${CMAKE_SOURCE_DIR}/src/files/include
            ${CMAKE_SOURCE_DIR}/src/common/include
        )
        target_compile_definitions(unit_test_apps_and_chooser PRIVATE
            TINEXUS_DEV_BUILD=1
            TINEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
        )
        target_link_libraries(unit_test_apps_and_chooser PRIVATE
            tinexus_chooser_core
            tinexus_files_core
            tinexus_common
            tinexus_warnings
            tinexus_sanitizers
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Quick
            Qt6::Widgets
            Qt6::Svg
            Qt6::DBus
            Qt6::Test
        )
        add_test(NAME unit_test_apps_and_chooser COMMAND unit_test_apps_and_chooser)
        set_tests_properties(unit_test_apps_and_chooser PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;TINEXUS_EDITOR_WHATS_NEW=${CMAKE_SOURCE_DIR}/src/editor/data/whats-new.json;TINEXUS_PHOTOS_WHATS_NEW=${CMAKE_SOURCE_DIR}/src/photos/data/whats-new.json;TINEXUS_CALC_WHATS_NEW=${CMAKE_SOURCE_DIR}/src/calc/data/whats-new.json"
        )
    endif()

    add_subdirectory(shell_integration)
    message(STATUS "Shell integration suite: test-shell-integration enabled")
    message(STATUS "  Run: cmake --build . --target test-shell-integration")
    message(STATUS "  For live layer-shell test: cmake -DSHELL_INTEGRATION_LAYERSHELL=ON .")
else()
    message(STATUS "Shell integration suite: Qt6 not found — test-shell-integration SKIPPED")
    message(STATUS "  Install Qt6 and re-run cmake to enable the migration gate.")
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    add_test(NAME unit_test_portal_conf_migration
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_portal_conf_migration.py)
    add_test(NAME integration_test_modal_dialog_foreign
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_modal_dialog_foreign.py)
    set_tests_properties(integration_test_modal_dialog_foreign PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_gestures_and_restore
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_gestures_and_restore.py)
    set_tests_properties(integration_test_gestures_and_restore PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp;TINEXUS_SETTINGS_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-settings-ui;TINEXUS_ABOUT_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-about;TINEXUS_MONITOR_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-monitor"
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_wayland_unique_globals
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_wayland_unique_globals.py)
    set_tests_properties(integration_test_wayland_unique_globals PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
    )
    add_test(NAME integration_test_ki103_eacces_pause
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_ki103_eacces_pause.py)
    set_tests_properties(integration_test_ki103_eacces_pause PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
    )
    add_test(NAME unit_test_ki082_portal_activation
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_ki082_portal_activation.py)
    set_tests_properties(unit_test_ki082_portal_activation PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
    add_executable(unit_test_ki095_output_telemetry
        unit/test_ki095_output_telemetry.cpp
    )
    target_include_directories(unit_test_ki095_output_telemetry PRIVATE
        ${CMAKE_SOURCE_DIR}/src/common/include
    )
    target_link_libraries(unit_test_ki095_output_telemetry PRIVATE
        tinexus_common
        tinexus_warnings
        tinexus_sanitizers
    )
    add_test(NAME unit_test_ki095_output_telemetry COMMAND unit_test_ki095_output_telemetry)
    add_test(NAME integration_test_comp_session_lock
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_session_lock.py)
    set_tests_properties(integration_test_comp_session_lock PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_session_lock_missing_bin
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_session_lock.py --missing-lock-bin)
    set_tests_properties(integration_test_comp_session_lock_missing_bin PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_shutdown_asan
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_shutdown_asan.py)
    set_tests_properties(integration_test_comp_shutdown_asan PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_multi_output
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_multi_output.py)
    set_tests_properties(integration_test_comp_multi_output PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_saved_disabled_output
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_saved_disabled_output.py)
    set_tests_properties(integration_test_comp_saved_disabled_output PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        TIMEOUT 30
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_display_layout_e2e
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_display_layout_e2e.py)
    set_tests_properties(integration_test_comp_display_layout_e2e PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp;TINEXUS_IPCD_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-ipcd"
        TIMEOUT 45
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_extend_no_overlap
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_extend_no_overlap.py
                     $<TARGET_FILE:tinexus-comp> $<TARGET_FILE:tinexus-ipcd>)
    set_tests_properties(integration_test_comp_extend_no_overlap PROPERTIES
        TIMEOUT 60
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_mirror_lock_security
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_mirror_lock_security.py)
    set_tests_properties(integration_test_comp_mirror_lock_security PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp;TINEXUS_IPCD_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-ipcd"
        TIMEOUT 45
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_mirror_composition
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_mirror_composition.py)
    set_tests_properties(integration_test_comp_mirror_composition PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp;TINEXUS_IPCD_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-ipcd"
        TIMEOUT 45
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_mirror_cursor
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_mirror_cursor.py)
    set_tests_properties(integration_test_comp_mirror_cursor PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp;TINEXUS_IPCD_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-ipcd"
        TIMEOUT 45
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_wallpaper_output_remove
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_wallpaper_output_remove.py)
    set_tests_properties(integration_test_wallpaper_output_remove PROPERTIES
        ENVIRONMENT "TINEXUS_WALLPAPER_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-wallpaper"
        TIMEOUT 20
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_window_state
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_window_state.py)
    set_tests_properties(integration_test_comp_window_state PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_focus_popups
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_focus_popups.py)
    add_test(NAME unit_test_serviced_sigchld
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_serviced_sigchld.py)
    add_test(NAME integration_test_suspend_lock_guard
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_suspend_lock_guard.py
                     $<TARGET_FILE:tinexus-comp>)
    set_tests_properties(integration_test_suspend_lock_guard PROPERTIES
        TIMEOUT 60
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_ki006_ext_lock_respawn
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_ki006_ext_lock_respawn.py
                     $<TARGET_FILE:tinexus-comp>)
    set_tests_properties(integration_test_ki006_ext_lock_respawn PROPERTIES
        TIMEOUT 60
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_ki002_overlay_kb
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_ki002_overlay_kb.py
                     $<TARGET_FILE:tinexus-comp>)
    set_tests_properties(integration_test_ki002_overlay_kb PROPERTIES
        ENVIRONMENT "TINEXUS_PROTO_DIR=${CMAKE_BINARY_DIR}/protocols"
        TIMEOUT 60
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_comp_lock_focus_input
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_comp_lock_focus_input.py
                     $<TARGET_FILE:tinexus-comp>)
    set_tests_properties(integration_test_comp_lock_focus_input PROPERTIES
        ENVIRONMENT "TINEXUS_PROTO_DIR=${CMAKE_BINARY_DIR}/protocols"
        TIMEOUT 90
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_lock_client_disconnect
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_lock_client_disconnect.py
                     $<TARGET_FILE:tinexus-lock>)
    set_tests_properties(integration_test_lock_client_disconnect PROPERTIES
        TIMEOUT 30
        SKIP_RETURN_CODE 77
    )
    add_test(NAME integration_test_ki070_ipcd_auth
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration/test_ki070_ipcd_auth.py
                     $<TARGET_FILE:tinexus-ipcd>)
    set_tests_properties(integration_test_ki070_ipcd_auth PROPERTIES
        TIMEOUT 60
        SKIP_RETURN_CODE 77
    )
    add_test(NAME unit_test_ki063_os_release_divert
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_ki063_os_release_divert.py)
    add_test(NAME unit_test_ki100_splash_pid
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_ki100_splash_pid.py)
    set_tests_properties(unit_test_ki100_splash_pid PROPERTIES
        ENVIRONMENT "TINEXUS_SPLASH_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-splash"
        TIMEOUT 30
        SKIP_RETURN_CODE 77
    )
    add_test(NAME unit_test_ki052_rootfs_shim
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_ki052_rootfs_shim.py)
    add_test(NAME unit_test_apt_suite_required
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_apt_suite_required.py)
    add_executable(unit_test_gtk3_css_migration
        unit/test_gtk3_css_migration.cpp
    )
    target_link_libraries(unit_test_gtk3_css_migration PRIVATE
        tinexus_common
        tinexus_warnings
        tinexus_sanitizers
    )
    target_compile_definitions(unit_test_gtk3_css_migration PRIVATE
        TINEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    add_test(NAME unit_test_gtk3_css_migration COMMAND unit_test_gtk3_css_migration)
    add_executable(unit_test_gtk_portal_sync
        unit/test_gtk_portal_sync.cpp
    )
    target_link_libraries(unit_test_gtk_portal_sync PRIVATE
        tinexus_common
        tinexus_warnings
        tinexus_sanitizers
    )
    target_compile_definitions(unit_test_gtk_portal_sync PRIVATE
        TINEXUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    add_test(NAME unit_test_gtk_portal_sync COMMAND unit_test_gtk_portal_sync)
    add_executable(unit_test_qt5ct_portal_sync
        unit/test_qt5ct_portal_sync.cpp
    )
    target_link_libraries(unit_test_qt5ct_portal_sync PRIVATE
        tinexus_common
        tinexus_warnings
        tinexus_sanitizers
    )
    add_test(NAME unit_test_qt5ct_portal_sync COMMAND unit_test_qt5ct_portal_sync)
    find_program(DBUS_RUN_SESSION_BIN dbus-run-session)
    if(DBUS_RUN_SESSION_BIN)
        add_executable(unit_test_ki051_dbus_auth
            unit/test_ki051_dbus_auth.cpp
            ${CMAKE_SOURCE_DIR}/src/serviced/logind_mimic.cpp
            ${CMAKE_SOURCE_DIR}/src/serviced/power_profile_service.cpp
        )
        target_include_directories(unit_test_ki051_dbus_auth PRIVATE
            ${CMAKE_SOURCE_DIR}/src/serviced/include
        )
        target_link_libraries(unit_test_ki051_dbus_auth PRIVATE
            tinexus_common
            tinexus_warnings
            tinexus_sanitizers
            systemd
        )
        add_test(NAME unit_test_ki051_dbus_auth
                 COMMAND ${DBUS_RUN_SESSION_BIN} -- $<TARGET_FILE:unit_test_ki051_dbus_auth>)
        set_tests_properties(unit_test_ki051_dbus_auth PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    add_test(NAME unit_test_calamares_branding
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_calamares_branding.py)
    set_tests_properties(unit_test_calamares_branding PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME unit_test_ki094_udev_probe
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_ki094_udev_probe.py)
    add_test(NAME unit_test_ki101_lsb_os_release
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_ki101_lsb_os_release.py)
    add_test(NAME unit_test_ki054_esp_size
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_ki054_esp_size.py)
    add_test(NAME unit_test_firefox_window_controls
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/unit/test_firefox_window_controls.py)
    set_tests_properties(integration_test_comp_focus_popups PROPERTIES
        ENVIRONMENT "TINEXUS_COMP_BIN=${CMAKE_BINARY_DIR}/bin/tinexus-comp"
        SKIP_RETURN_CODE 77
    )
endif()
