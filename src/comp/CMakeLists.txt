# SPDX-License-Identifier: GPL-2.0-or-later
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
pkg_check_modules(WLROOTS REQUIRED IMPORTED_TARGET wlroots-0.19)
pkg_check_modules(DRM REQUIRED IMPORTED_TARGET libdrm)
pkg_check_modules(VULKAN REQUIRED IMPORTED_TARGET vulkan)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
pkg_check_modules(PIXMAN REQUIRED IMPORTED_TARGET pixman-1)
pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)

add_executable(tinexus-comp
    main.cpp
    server/server.cpp
    server/global_registry.cpp
    server/surface_tree.cpp
    backend/wlroots_backend.cpp
    backend/wlroots_session_lock.cpp
    backend/wlroots_lifecycle.cpp
    backend/wlroots_input.cpp
    backend/wlroots_xdg_shell.cpp
    backend/wlroots_layer_shell.cpp
    backend/wlroots_focus_alttab.cpp
    backend/wlroots_window_state.cpp
    backend/wlroots_xwayland.cpp
    backend/wlroots_outputs.cpp
    backend/wlroots_idle_power.cpp
    backend/wlroots_decorations.cpp
    backend/wlroots_diffusion.cpp
    backend/wlroots_composite.cpp
    backend/wlroots_thumbnails.cpp
    backend/wlroots_placement.cpp
    backend/wlroots_gestures.cpp
    backend/wlroots_cursor_visuals.cpp
    backend/wlroots_dnd_clipboard.cpp
    backend/wlroots_cursor_helpers.cpp
    backend/wlroots_foreign_toplevel.cpp
    backend/wlroots_test_hooks.cpp
    backend/wlroots_splash.cpp
    backend/wlroots_touchpad.cpp
    backend/wlroots_runtime_env.cpp
    surface/surface_state.cpp
    surface/configure_serial.cpp
    surface/buffer_manager.cpp
    surface/frame_callback.cpp
    surface/resource_cleanup.cpp
    window/decoration_assets.cpp
    window/decoration_manager.cpp
    input/keymap_engine.cpp
    input/interaction_controller.cpp
    input/seat_manager.cpp
    output/output.cpp
    output/output_manager.cpp
    output/display_config_store.cpp
    cursor/cursor_manager.cpp
    window/window_rules.cpp
    focus/focus_manager.cpp
    workspace/workspace_manager.cpp
    shell/shell_state.cpp
    render/frame_scheduler.cpp
    render/diffusion_gl_warp.cpp
    animation/animation.cpp
    animation/animation_manager.cpp
    input/shortcut_engine.cpp
    surface/surface_manager.cpp
    surface/layer_shell_manager.cpp
    surface/blur_manager.cpp
    surface/exclusive_zone_calculator.cpp
    server/protocol_dispatcher.cpp
    render/damage_tracker.cpp
    output/output_layout.cpp
)

target_include_directories(tinexus-comp PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/server/include
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/include
    ${CMAKE_CURRENT_SOURCE_DIR}/output/include
    ${CMAKE_CURRENT_SOURCE_DIR}/cursor/include
    ${CMAKE_CURRENT_SOURCE_DIR}/window/include
    ${CMAKE_CURRENT_SOURCE_DIR}/focus/include
    ${CMAKE_CURRENT_SOURCE_DIR}/workspace/include
    ${CMAKE_CURRENT_SOURCE_DIR}/shell/include
    ${CMAKE_CURRENT_SOURCE_DIR}/render/include
    ${CMAKE_CURRENT_SOURCE_DIR}/animation/include
    ${CMAKE_CURRENT_SOURCE_DIR}/input/include
    ${CMAKE_CURRENT_SOURCE_DIR}/surface/include
    ../ipcd/include
)

target_compile_definitions(tinexus-comp PRIVATE WLR_USE_UNSTABLE=1)

# Legacy monolith left untouched during public-readiness cleanup; isolate its pre-existing warnings so -Werror works cleanly elsewhere.
set_source_files_properties(backend/wlroots_backend.cpp
    backend/wlroots_runtime_env.cpp
    backend/wlroots_touchpad.cpp
    backend/wlroots_splash.cpp
    backend/wlroots_test_hooks.cpp
    backend/wlroots_foreign_toplevel.cpp
    backend/wlroots_cursor_helpers.cpp
    backend/wlroots_dnd_clipboard.cpp
    backend/wlroots_cursor_visuals.cpp
    backend/wlroots_gestures.cpp
    backend/wlroots_placement.cpp
    backend/wlroots_thumbnails.cpp
    backend/wlroots_composite.cpp
    backend/wlroots_diffusion.cpp
    backend/wlroots_decorations.cpp
    backend/wlroots_idle_power.cpp
    backend/wlroots_outputs.cpp
    backend/wlroots_xwayland.cpp
    backend/wlroots_window_state.cpp
    backend/wlroots_focus_alttab.cpp
    backend/wlroots_layer_shell.cpp
    backend/wlroots_xdg_shell.cpp
    backend/wlroots_input.cpp
    backend/wlroots_lifecycle.cpp
    backend/wlroots_session_lock.cpp PROPERTIES
    COMPILE_OPTIONS "-Wno-conversion;-Wno-sign-conversion;-Wno-shadow;-Wno-double-promotion;-Wno-extra"
)

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(LIBINPUT QUIET IMPORTED_TARGET libinput)
endif()

target_link_libraries(tinexus-comp PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    tinexus_protocols
    PkgConfig::WAYLAND_SERVER
    PkgConfig::WLROOTS
    PkgConfig::DRM
    PkgConfig::VULKAN
    EGL
    GLESv2
    PkgConfig::XKBCOMMON
    PkgConfig::PIXMAN
    PkgConfig::SYSTEMD
    $<IF:$<TARGET_EXISTS:PkgConfig::LIBINPUT>,PkgConfig::LIBINPUT,input>
)

target_link_options(tinexus-comp PRIVATE -rdynamic)

install(TARGETS tinexus-comp RUNTIME DESTINATION bin)
