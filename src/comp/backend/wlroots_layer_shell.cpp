// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

struct wlr_output* WlrootsBackend::resolve_output_for_layer_surface(struct wlr_layer_surface_v1* layer_surface) const {
        if (layer_surface && layer_surface->output) {
            return layer_surface->output;
        }
        struct wlr_output* out = nullptr;
        if (m_cursor) {
            out = wlr_output_layout_output_at(m_output_layout, m_cursor->x, m_cursor->y);
        }
        if (!out && m_active_toplevel) {
            out = get_output_for_toplevel(m_active_toplevel);
        }
        if (!out) {
            out = wlr_output_layout_output_at(m_output_layout, 0, 0);
        }
        if (!out) {
            for (const auto& o : m_outputs) {
                if (o && o->get_wlr_output()) {
                    struct wlr_box box{};
                    wlr_output_layout_get_box(m_output_layout, o->get_wlr_output(), &box);
                    if (box.width > 0 && box.height > 0) {
                        out = o->get_wlr_output();
                        break;
                    }
                }
            }
        }
        if (!out && !m_outputs.empty() && m_outputs.front()) {
            out = m_outputs.front()->get_wlr_output();
        }
        return out;
    }

bool WlrootsBackend::is_trusted_overlay_exclusive_client(pid_t pid) noexcept {
        if (pid <= 0) return false;
        char exe_buf[4096]{};
        const std::string proc_exe = "/proc/" + std::to_string(pid) + "/exe";
        const ssize_t n = ::readlink(proc_exe.c_str(), exe_buf, sizeof(exe_buf) - 1);
        if (n <= 0) return false;
        exe_buf[n] = '\0';
        const std::string_view exe_path(exe_buf, static_cast<size_t>(n));
        if (exe_path.ends_with(" (deleted)")) return false;

        static constexpr const char* kTrustedBins[] = {
            "tinexus-lock",
            "tinexus-shell",
            "tinexus-launcher",
            "tinexus-polkit-agent",
            "tinexus-screencast-chooser",
        };
        for (const char* name : kTrustedBins) {
            if (exe_path == std::string("/usr/bin/") + name) {
                return true;
            }
        }

        // Allow sibling binaries when tinexus-comp runs from a non-/usr/bin build/test dir.
        char self_buf[4096]{};
        const ssize_t sn = ::readlink("/proc/self/exe", self_buf, sizeof(self_buf) - 1);
        if (sn > 0) {
            self_buf[sn] = '\0';
            const std::filesystem::path self_dir = std::filesystem::path(self_buf).parent_path();
            if (!self_dir.empty() && self_dir != "/usr/bin") {
                for (const char* name : kTrustedBins) {
                    if (exe_path == (self_dir / name).string()) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

void WlrootsBackend::handle_new_layer_surface(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_layer_surface_listener);
        auto* layer_surface = static_cast<struct wlr_layer_surface_v1*>(data);
        if (!self || !layer_surface || !layer_surface->surface) {
            log::warn("[LayerShell] Ignoring null layer surface");
            return;
        }

        log::info("[LayerShell] New layer surface created: namespace='{}', layer={}",
            layer_surface->wl_namespace ? layer_surface->wl_namespace : "none",
            static_cast<int>(layer_surface->pending.layer));

        if (!layer_surface->output) {
            layer_surface->output = self->resolve_output_for_layer_surface();
        }

        struct wlr_scene_tree* parent = self->scene_tree_for_layer(layer_surface->pending.layer);

        struct wlr_scene_layer_surface_v1* scene_layer =
            wlr_scene_layer_surface_v1_create(parent, layer_surface);
        if (!scene_layer) {
            log::error("[LayerShell] Failed to create scene layer surface for namespace='{}'",
                       layer_surface->wl_namespace ? layer_surface->wl_namespace : "none");
            return;
        }
        layer_surface->data = scene_layer->tree;

        auto* wrapper = new LayerSurfaceWrapper();
        wrapper->layer_surface = layer_surface;
        wrapper->scene_layer = scene_layer;
        wrapper->backend = self;
        wrapper->last_layer = layer_surface->pending.layer;
        set_layer_surface_output(wrapper, layer_surface->output);

        // Register layer surface with SurfaceManager to track lifecycle
        pid_t client_pid = -1;
        if (layer_surface->resource) {
            struct wl_client* client = wl_resource_get_client(layer_surface->resource);
            if (client) {
                wl_client_get_credentials(client, &client_pid, nullptr, nullptr);
            }
        }
        wrapper->surface_id = SurfaceManager::instance().create_surface(
            client_pid,
            layer_surface->wl_namespace ? layer_surface->wl_namespace : ""
        );
        SurfaceManager::instance().assign_role(wrapper->surface_id, SurfaceRole::LayerSurface);

        self->m_layer_surfaces.push_back(wrapper);

        const std::string ns = layer_surface->wl_namespace ? layer_surface->wl_namespace : "";
        if (BlurManager::instance().is_namespace_blurred(ns) || BlurManager::instance().is_surface_blurred(layer_surface->surface)) {
            log::info("[LayerShell] Enabling Dual-Kawase background blur for surface in namespace '{}'", ns);
            BlurManager::instance().register_surface_blur(layer_surface->surface, nullptr);
        }

        wrapper->destroy.notify = [](struct wl_listener* l, void* d) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, destroy);
            WlrootsBackend* b = w->backend;
            struct wlr_output* out = (w->layer_surface) ? w->layer_surface->output : nullptr;
            const char* destroyed_ns = (w->layer_surface && w->layer_surface->wl_namespace)
                ? w->layer_surface->wl_namespace : "";
            const bool is_lock_ns = (std::strcmp(destroyed_ns, "tinexus-lock") == 0 ||
                                     std::strcmp(destroyed_ns, "lock") == 0 ||
                                     std::strcmp(destroyed_ns, "lockscreen") == 0);
            const bool is_dock_ns = (std::strcmp(destroyed_ns, "dock") == 0 ||
                                     std::strcmp(destroyed_ns, "tinexus-dock") == 0);
            const bool matches_active_lock_surface =
                (b && w->layer_surface && w->layer_surface->surface && w->layer_surface->surface == b->m_lock_surface);
            const bool was_lock_layer = b && b->m_is_locked && b->m_current_lock == nullptr && (
                matches_active_lock_surface ||
                (b->m_lock_surface == nullptr && is_lock_ns)
            );

            // Defend against memory reuse bug: clear focus if this was the focused surface
            bool had_kb_focus = false;
            if (w->layer_surface && w->layer_surface->surface) {
                BlurManager::instance().unregister_surface_blur(w->layer_surface->surface);
                if (FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                    had_kb_focus = true;
                }
            }

            // CRITICAL: Unregister w from tracking FIRST before enabling surfaces or deleting w
            if (b) {
                auto it = std::find(b->m_layer_surfaces.begin(), b->m_layer_surfaces.end(), w);
                if (it != b->m_layer_surfaces.end()) {
                    b->m_layer_surfaces.erase(it);
                }
            }

            // Remove surface record from SurfaceManager to prevent record accumulation
            if (w->surface_id != 0) {
                SurfaceManager::instance().remove_surface(w->surface_id);
                w->surface_id = 0;
            }

            // Bug 6: guard all three link removals to match the popup destroy
            // handler pattern and prevent double-remove under reentrancy.
            if (w->destroy.link.next) { wl_list_remove(&w->destroy.link); w->destroy.link.next = nullptr; }
            if (w->commit.link.next)  { wl_list_remove(&w->commit.link);  w->commit.link.next  = nullptr; }
            if (w->map.link.next)     { wl_list_remove(&w->map.link);     w->map.link.next     = nullptr; }
            if (w->unmap.link.next)   { wl_list_remove(&w->unmap.link);   w->unmap.link.next   = nullptr; }
            if (w->output_destroy.link.next) { wl_list_remove(&w->output_destroy.link); w->output_destroy.link.next = nullptr; }
            w->tracked_output = nullptr;
            delete w;

            if (is_dock_ns && b) {
                b->m_dock_blur_visible = false;
                b->m_has_dock_blur_rect = false;
            }

            if (was_lock_layer && b && b->m_is_locked) {
                if (b->m_greeter_mode) {
                    log::info("[LayerShell] Greeter lock layer destroyed — marking greeter UNLOCKED");
                    b->m_greeter_locked = false;
                    b->sync_locked_flag();
                    b->set_lock_surface(nullptr);
                    b->set_layer_surfaces_enabled(true);
                } else {
                    log::warn("[LayerShell] Lock screen layer destroyed while locked — keeping session LOCKED");
                    b->set_lock_surface(nullptr);
                    b->m_lock_sm.surface_destroyed();
                    b->sync_locked_flag();
                    b->update_lock_cover_geometry();
                }
            } else if (matches_active_lock_surface && b) {
                b->set_lock_surface(nullptr);
                b->m_lock_sm.surface_destroyed();
                b->update_lock_cover_geometry();
            }

            if (b && (was_lock_layer || had_kb_focus) && !b->m_is_locked) {
                b->restore_top_window_focus();
            }

            if (b && out) {
                b->rearrange_layers(out);
            }
            if (b) {
                b->mark_output_overlay_dirty(out, true);
            }
        };
        wl_signal_add(&layer_surface->events.destroy, &wrapper->destroy);

        wrapper->map.notify = [](struct wl_listener* l, void* /*d*/) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, map);
            if (!w || !w->backend || !w->layer_surface) return;
            const char* ns = w->layer_surface->wl_namespace;
            const bool is_lock_ns = (ns && (std::strcmp(ns, "tinexus-lock") == 0 ||
                                            std::strcmp(ns, "lock") == 0 ||
                                            std::strcmp(ns, "lockscreen") == 0));
            bool allow_enable = !w->backend->m_is_locked;
            if (is_lock_ns && w->layer_surface->surface) {
                if (w->backend->m_greeter_mode) {
                    if (w->backend->m_lock_surface == nullptr ||
                        w->backend->m_lock_surface == w->layer_surface->surface ||
                        wl_resource_get_client(w->backend->m_lock_surface->resource) ==
                            wl_resource_get_client(w->layer_surface->surface->resource)) {
                        allow_enable = true;
                    }
                } else {
                    pid_t client_pid = -1;
                    if (w->layer_surface->surface->resource) {
                        if (struct wl_client* cl = wl_resource_get_client(w->layer_surface->surface->resource)) {
                            wl_client_get_credentials(cl, &client_pid, nullptr, nullptr);
                        }
                    }
                    const pid_t expected_pid = w->backend->m_lock_sm.tracked_pid();
                    allow_enable = w->backend->m_lock_sm.is_locked() && expected_pid > 0 && client_pid == expected_pid;
                }
            }
            if (w->backend->is_output_mirrored(w->layer_surface->output) && !is_lock_ns) {
                allow_enable = false;
            }
            if (w->scene_layer && w->scene_layer->tree) {
                wlr_scene_node_set_enabled(&w->scene_layer->tree->node, allow_enable);
            }
            if (w->layer_surface->output) {
                w->backend->rearrange_layers(w->layer_surface->output);
            }
            w->backend->mark_output_overlay_dirty(w->layer_surface->output, true);
        };
        wl_signal_add(&layer_surface->surface->events.map, &wrapper->map);

        wrapper->unmap.notify = [](struct wl_listener* l, void* d) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, unmap);
            if (w && w->layer_surface && w->layer_surface->surface) {
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                }
                const char* ns = w->layer_surface->wl_namespace;
                if (w->backend && ns && (std::strcmp(ns, "dock") == 0 || std::strcmp(ns, "tinexus-dock") == 0)) {
                    w->backend->m_dock_blur_visible = false;
                    w->backend->m_has_dock_blur_rect = false;
                }
                if (w->backend && FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                    if (w->backend->m_is_locked) {
                        FocusManager::instance().set_keyboard_focus(w->backend->m_lock_surface);
                    } else {
                        w->backend->restore_top_window_focus();
                    }
                }
                if (w->backend && w->layer_surface->output) {
                    w->backend->rearrange_layers(w->layer_surface->output);
                }
                if (w->backend) {
                    w->backend->mark_output_overlay_dirty(w->layer_surface->output, true);
                }
            }
        };
        wl_signal_add(&layer_surface->surface->events.unmap, &wrapper->unmap);

        wrapper->commit.notify = [](struct wl_listener* l, void* d) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, commit);
            if (!w || !w->layer_surface || !w->scene_layer || !w->backend) return;
            if (w->layer_surface->current.layer != w->last_layer) {
                w->last_layer = w->layer_surface->current.layer;
                struct wlr_scene_tree* target_tree = w->backend->scene_tree_for_layer(w->last_layer);
                if (target_tree && w->scene_layer->tree) {
                    wlr_scene_node_reparent(&w->scene_layer->tree->node, target_tree);
                    log::info("[LayerShell] Reparented namespace='{}' to layer={}",
                              w->layer_surface->wl_namespace ? w->layer_surface->wl_namespace : "none",
                              static_cast<int>(w->last_layer));
                }
            }
            const bool is_overlay_exclusive =
                (w->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY &&
                 w->layer_surface->current.keyboard_interactive ==
                     ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
            if (!is_overlay_exclusive) {
                w->overlay_exclusive_downgraded = false;
            } else {
                pid_t client_pid = -1;
                if (w->layer_surface->surface && w->layer_surface->surface->resource) {
                    if (struct wl_client* cl = wl_resource_get_client(w->layer_surface->surface->resource)) {
                        wl_client_get_credentials(cl, &client_pid, nullptr, nullptr);
                    }
                }
                if (!WlrootsBackend::is_trusted_overlay_exclusive_client(client_pid)) {
                    if (!w->overlay_exclusive_downgraded) {
                        log::warn("[LayerShell] Downgrading OVERLAY exclusive keyboard focus to on-demand for '{}' (pid={})",
                                  w->layer_surface->wl_namespace ? w->layer_surface->wl_namespace : "unnamed",
                                  client_pid);
                        w->overlay_exclusive_downgraded = true;
                    }
                    // Downgrade both current and pending so subsequent buffer commits do not
                    // replay EXCLUSIVE keyboard interactivity inside wlroots (KI-104).
                    w->layer_surface->current.keyboard_interactive =
                        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
                    w->layer_surface->pending.keyboard_interactive =
                        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
                } else {
                    w->overlay_exclusive_downgraded = false;
                }
            }
            if (w->layer_surface->initial_commit || w->layer_surface->current.committed != 0) {
                if (!w->layer_surface->output) {
                    set_layer_surface_output(w, w->backend->resolve_output_for_layer_surface());
                }
                if (w->layer_surface->output) {
                    w->backend->rearrange_layers(w->layer_surface->output);
                }
            }

            if (w->layer_surface->current.exclusive_zone != w->last_exclusive_zone) {
                w->last_exclusive_zone = w->layer_surface->current.exclusive_zone;
                if (w->layer_surface->output) {
                    w->backend->recalculate_output_work_area(w->layer_surface->output);
                }
            }

            log::debug("[LayerShell] commit.notify! namespace={}, actual_height={}",
                w->layer_surface->wl_namespace ? w->layer_surface->wl_namespace : "null",
                w->layer_surface->surface->current.height);

            // Bug 4: replaced std::string(ns) == "literal" with strcmp to
            // eliminate heap allocations on every commit (~180/sec under normal
            // shell+dock+wallpaper usage). "tinexus-launcher" exceeds SSO.
            const char* ns = w->layer_surface->wl_namespace;
            bool is_launcher = (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0));
            bool is_lock_ns = (ns && (strcmp(ns, "tinexus-lock") == 0 ||
                                      strcmp(ns, "lock") == 0 ||
                                      strcmp(ns, "lockscreen") == 0));

            if (w->backend->is_output_mirrored(w->layer_surface->output) && !is_lock_ns) {
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                }
                return;
            }

            if (is_lock_ns && w->layer_surface->surface && w->layer_surface->surface->mapped) {
                if (!w->backend->m_greeter_mode) {
                    pid_t client_pid = -1;
                    if (w->layer_surface->surface->resource) {
                        if (struct wl_client* cl = wl_resource_get_client(w->layer_surface->surface->resource)) {
                            wl_client_get_credentials(cl, &client_pid, nullptr, nullptr);
                        }
                    }
                    const pid_t expected_pid = w->backend->m_lock_sm.tracked_pid();
                    if (!w->backend->m_lock_sm.is_locked() || expected_pid <= 0 || client_pid != expected_pid) {
                        log::warn("[LayerShell] Rejecting unauthorized lock-namespace surface '{}' from pid={} (tracked_pid={})",
                                  ns ? ns : "", client_pid, expected_pid);
                        if (w->scene_layer && w->scene_layer->tree) {
                            wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                        }
                        return;
                    }
                    const bool need_hide_layers = (w->backend->m_lock_surface != w->layer_surface->surface);
                    w->backend->m_lock_sm.lock_surface_mapped();
                    w->backend->sync_locked_flag();
                    w->backend->set_lock_surface(w->layer_surface->surface);
                    if (need_hide_layers) {
                        w->backend->set_layer_surfaces_enabled(false);
                    }
                    w->backend->update_lock_cover_geometry();
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_set_enabled(&w->scene_layer->tree->node, true);
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                    w->backend->dismiss_splash_curtain("layer-lock");
                } else {
                    if (w->backend->m_is_locked && w->backend->m_lock_surface != nullptr &&
                        w->backend->m_lock_surface != w->layer_surface->surface) {
                        struct wl_client* existing_client = wl_resource_get_client(w->backend->m_lock_surface->resource);
                        struct wl_client* incoming_client = wl_resource_get_client(w->layer_surface->surface->resource);
                        if (existing_client != incoming_client) {
                            log::warn("[LayerShell] Rejecting unauthorized lock-namespace surface while session already locked");
                            if (w->scene_layer && w->scene_layer->tree) {
                                wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                            }
                            return;
                        }
                    }
                    const bool need_hide_layers = (w->backend->m_lock_surface != w->layer_surface->surface);
                    w->backend->m_greeter_locked = true;
                    w->backend->sync_locked_flag();
                    w->backend->set_lock_surface(w->layer_surface->surface);
                    if (need_hide_layers) {
                        w->backend->set_layer_surfaces_enabled(false);
                    }
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_set_enabled(&w->scene_layer->tree->node, true);
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                    w->backend->dismiss_splash_curtain("layer-lock");
                }
            } else if (!w->backend->m_is_locked && ns && w->layer_surface->surface && w->layer_surface->surface->mapped) {
                if (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "shell") == 0 ||
                    strcmp(ns, "tinexus-dock") == 0 || strcmp(ns, "dock") == 0) {
                    w->backend->dismiss_splash_curtain(ns);
                }
                if (is_dock_layer_namespace(ns) && w->backend->m_shell_appgrid_blur_active &&
                    w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                }
            }

            if (is_launcher) {
                if (w->backend->m_is_locked) {
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                    }
                    return;
                }
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                }
                if (w->layer_surface->surface && w->layer_surface->surface->mapped) {
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        log::info("[LayerShell] Granting keyboard focus to Launcher");
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                }
            } else if (!w->backend->m_is_locked && ns && strcmp(ns, "tinexus-desktop-menu") == 0 &&
                       w->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY &&
                       w->layer_surface->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE &&
                       w->layer_surface->surface && w->layer_surface->surface->mapped) {
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                }
                if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                    log::info("[LayerShell] Granting keyboard focus to desktop context menu");
                    FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                }
            }

            // Generic ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE support for
            // overlay/top modal layer surfaces (e.g. tinexus-polkit-agent auth dialogs).
            const bool is_shell_ns = (ns && strcmp(ns, "tinexus-shell") == 0);
            if (!is_lock_ns && !is_launcher && !is_shell_ns &&
                !w->backend->m_is_locked &&
                w->layer_surface->surface && w->layer_surface->surface->mapped) {
                const bool is_top_or_overlay =
                    (w->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY ||
                     w->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP);
                if (is_top_or_overlay &&
                    w->layer_surface->current.keyboard_interactive ==
                        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        log::info("[LayerShell] Granting EXCLUSIVE keyboard focus to '{}'",
                                  ns ? ns : "unnamed");
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                } else if (w->layer_surface->current.keyboard_interactive ==
                               ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE &&
                           FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                    w->backend->restore_top_window_focus();
                }
            }

            // Auto-focus heuristic for the unified shell using active input region extents
            // and layer-shell keyboard_interactive policy (so non-interactive toasts never steal focus).
            if (w->layer_surface->wl_namespace && strcmp(w->layer_surface->wl_namespace, "tinexus-shell") == 0) {
                const pixman_box32_t* ext = pixman_region32_extents(&w->layer_surface->surface->input_region);
                const bool kb_allowed =
                    (w->layer_surface->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
                const bool has_interactive_flyout = kb_allowed && ext && (ext->y2 > 100);
                const bool overlay_modal_active = w->backend->has_exclusive_overlay_surface(w->layer_surface->surface);
                if (has_interactive_flyout && !overlay_modal_active) {
                    if (!w->backend->m_is_locked && FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        log::info("[LayerShell] Active flyout input_region y2={} > 100. Granting keyboard focus to Shell.", ext->y2);
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                } else if (!overlay_modal_active) {
                    if (FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                        FocusManager::instance().set_keyboard_focus(nullptr);
                        
                        // Restore focus to top MRU window on the active workspace
                        if (!w->backend->m_is_locked) {
                            w->backend->restore_top_window_focus();
                        } else {
                            FocusManager::instance().set_keyboard_focus(w->backend->m_lock_surface);
                        }
                    }
                }
            }

            const bool has_buf_commit =
                (w->layer_surface->surface->current.committed & WLR_SURFACE_STATE_BUFFER) != 0;
            if (has_buf_commit && w->layer_surface->wl_namespace) {
                auto bit = w->backend->m_surface_blur_regions.find(w->layer_surface->wl_namespace);
                if (bit != w->backend->m_surface_blur_regions.end() && bit->second.has_pending) {
                    bit->second.active = std::move(bit->second.pending);
                    bit->second.has_active = true;
                    bit->second.has_pending = false;
                }
            }

            // Wake composited overlay repaint immediately on ANY layer-surface state/buffer commit
            // so m_overlay_scene clients (dock, shell, launcher) never starve waiting on frame_done.
            // Scope dirtying to the layer surface's own output so activity on one monitor does not
            // force a full repaint/cross-GPU copy on idle monitors.
            const bool overlay_commit =
                (w->layer_surface->surface->current.committed != 0);
            w->backend->mark_output_overlay_dirty(w->layer_surface->output, overlay_commit);
        };
        wl_signal_add(&layer_surface->surface->events.commit, &wrapper->commit);
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_toplevel_from_node(struct wlr_scene_node* node) {
        if (!node) return nullptr;
        for (struct wlr_scene_node* cur = node; cur != nullptr; cur = (cur->parent ? &cur->parent->node : nullptr)) {
            for (const auto& w : m_toplevels) {
                if (w->scene_tree && &w->scene_tree->node == cur) {
                    return w.get();
                }
            }
        }
        return nullptr;
    }

WlrootsBackend::XwaylandWrapper* WlrootsBackend::find_xwayland_from_node(struct wlr_scene_node* node) {
        if (!node) return nullptr;
        for (struct wlr_scene_node* cur = node; cur != nullptr; cur = (cur->parent ? &cur->parent->node : nullptr)) {
            for (const auto& w : m_xwayland_surfaces) {
                if (w->scene_tree && &w->scene_tree->node == cur) {
                    return w.get();
                }
            }
        }
        return nullptr;
    }

struct wlr_output* WlrootsBackend::get_output_for_xwayland(XwaylandWrapper* wrapper) {
        if (!wrapper || !wrapper->xsurface) return nullptr;
        struct wlr_output* out = wlr_output_layout_output_at(
            m_output_layout, wrapper->xsurface->x, wrapper->xsurface->y);
        if (!out && !m_outputs.empty()) {
            out = m_outputs.front()->get_wlr_output();
        }
        return out;
    }

} // namespace tinexus::comp
