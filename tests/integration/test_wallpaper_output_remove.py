#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Deterministic headless test for tinexus-wallpaper output removal.

Uses a tiny mock Wayland server (libwayland-server + zwlr_layer_shell_v1) to
drive the real tinexus-wallpaper binary through the exact live bug sequence:
  1. Announce output #1 -> client creates layer_surface #1 -> server configures it.
  2. Announce output #2 -> client creates layer_surface #2 -> NOT configured yet.
  3. Destroy output #1 global (wl_registry.global_remove for output #1).
  4. Assert layer_surface #1 IS destroyed, and unconfigured layer_surface #2
     is NOT destroyed.
"""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

MOCK_SERVER_SRC = r"""
#define _GNU_SOURCE
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include "wlr-layer-shell-unstable-v1-protocol.h"

struct mock_server {
    struct wl_display *dpy;
    struct wl_event_loop *loop;
    struct wl_global *out1_global;
    struct wl_global *out2_global;
    struct wl_resource *out1_res;
    struct wl_resource *out2_res;
    struct wl_resource *ls1;
    struct wl_resource *ls2;
    bool ls1_destroyed;
    bool ls2_destroyed;
    bool ls1_configured;
    int step;
    int step_ticks;
    bool done;
    int exit_code;
};

static void noop_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

static void surf_commit(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    struct mock_server *s = (struct mock_server *)wl_resource_get_user_data(r);
    if (!s) return;
    if (s->ls1 && !s->ls1_configured && wl_resource_get_user_data(s->ls1) == r) {
        s->ls1_configured = true;
        zwlr_layer_surface_v1_send_configure(s->ls1, wl_display_next_serial(s->dpy), 1920, 1080);
    }
}
static void surf_noop_obj(struct wl_client *c, struct wl_resource *r, struct wl_resource *o) {(void)c;(void)r;(void)o;}
static void surf_noop_i4(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b, int32_t d, int32_t e) {(void)c;(void)r;(void)a;(void)b;(void)d;(void)e;}
static void surf_noop_buf(struct wl_client *c, struct wl_resource *r, struct wl_resource *b, int32_t x, int32_t y) {(void)c;(void)r;(void)b;(void)x;(void)y;}
static void surf_noop_i1(struct wl_client *c, struct wl_resource *r, int32_t a) {(void)c;(void)r;(void)a;}
static void surf_noop_u1(struct wl_client *c, struct wl_resource *r, uint32_t a) {(void)c;(void)r;(void)a;}
static void surf_noop_i2(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b) {(void)c;(void)r;(void)a;(void)b;}
static void surf_frame(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct wl_resource *cb = wl_resource_create(c, &wl_callback_interface, 1, id);
    wl_callback_send_done(cb, 0);
    wl_resource_destroy(cb);
}
static const struct wl_surface_interface surf_impl = {
    .destroy = noop_destroy,
    .attach = surf_noop_buf,
    .damage = surf_noop_i4,
    .frame = surf_frame,
    .set_opaque_region = surf_noop_obj,
    .set_input_region = surf_noop_obj,
    .commit = surf_commit,
    .set_buffer_transform = surf_noop_i1,
    .set_buffer_scale = surf_noop_i1,
    .damage_buffer = surf_noop_i4,
    .offset = surf_noop_i2,
};

static void comp_create_surface(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct mock_server *s = (struct mock_server *)wl_resource_get_user_data(r);
    struct wl_resource *sr = wl_resource_create(c, &wl_surface_interface, wl_resource_get_version(r), id);
    wl_resource_set_implementation(sr, &surf_impl, s, NULL);
}
static void comp_create_region(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct wl_resource *rr = wl_resource_create(c, &wl_region_interface, 1, id);
    (void)r;
    static const struct wl_region_interface ri = {
        .destroy = noop_destroy,
        .add = surf_noop_i4,
        .subtract = surf_noop_i4,
    };
    wl_resource_set_implementation(rr, &ri, NULL, NULL);
}
static const struct wl_compositor_interface comp_impl = {
    .create_surface = comp_create_surface,
    .create_region = comp_create_region,
};
static void bind_comp(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    struct wl_resource *r = wl_resource_create(c, &wl_compositor_interface, ver < 4 ? ver : 4, id);
    wl_resource_set_implementation(r, &comp_impl, data, NULL);
}

static void ls_res_destroyed(struct wl_resource *r) {
    struct mock_server *s = (struct mock_server *)wl_resource_get_user_data(r);
    if (!s) return;
    if (r == s->ls1) { s->ls1_destroyed = true; s->ls1 = NULL; }
    if (r == s->ls2) { s->ls2_destroyed = true; s->ls2 = NULL; }
}
static void ls_set_size(struct wl_client *c, struct wl_resource *r, uint32_t w, uint32_t h) {(void)c;(void)r;(void)w;(void)h;}
static void ls_set_anchor(struct wl_client *c, struct wl_resource *r, uint32_t a) {(void)c;(void)r;(void)a;}
static void ls_set_ez(struct wl_client *c, struct wl_resource *r, int32_t e) {(void)c;(void)r;(void)e;}
static void ls_set_margin(struct wl_client *c, struct wl_resource *r, int32_t t, int32_t ri, int32_t b, int32_t l) {(void)c;(void)r;(void)t;(void)ri;(void)b;(void)l;}
static void ls_set_kb(struct wl_client *c, struct wl_resource *r, uint32_t k) {(void)c;(void)r;(void)k;}
static void ls_get_popup(struct wl_client *c, struct wl_resource *r, struct wl_resource *p) {(void)c;(void)r;(void)p;}
static void ls_ack(struct wl_client *c, struct wl_resource *r, uint32_t ser) {(void)c;(void)r;(void)ser;}
static const struct zwlr_layer_surface_v1_interface ls_impl = {
    .set_size = ls_set_size,
    .set_anchor = ls_set_anchor,
    .set_exclusive_zone = ls_set_ez,
    .set_margin = ls_set_margin,
    .set_keyboard_interactivity = ls_set_kb,
    .get_popup = ls_get_popup,
    .ack_configure = ls_ack,
    .destroy = noop_destroy,
};

static void lsh_get_surface(struct wl_client *c, struct wl_resource *r, uint32_t id,
                            struct wl_resource *surf, struct wl_resource *output,
                            uint32_t layer, const char *ns) {
    (void)layer; (void)ns;
    struct mock_server *s = (struct mock_server *)wl_resource_get_user_data(r);
    struct wl_resource *lr = wl_resource_create(c, &zwlr_layer_surface_v1_interface, wl_resource_get_version(r), id);
    wl_resource_set_implementation(lr, &ls_impl, s, ls_res_destroyed);
    if (output == s->out1_res) {
        s->ls1 = lr;
        // Configure output 1 immediately on creation so it is marked configured.
        (void)surf;
        zwlr_layer_surface_v1_send_configure(lr, wl_display_next_serial(s->dpy), 1920, 1080);
        s->ls1_configured = true;
        fprintf(stderr, "[mock] ls1 created & configured\n");
    } else if (output == s->out2_res) {
        s->ls2 = lr;
        // Intentionally do NOT configure output 2 yet!
        fprintf(stderr, "[mock] ls2 created (left UNCONFIGURED)\n");
    }
}
static const struct zwlr_layer_shell_v1_interface lsh_impl = {
    .get_layer_surface = lsh_get_surface,
    .destroy = noop_destroy,
};
static void bind_lsh(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    struct wl_resource *r = wl_resource_create(c, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4, id);
    wl_resource_set_implementation(r, &lsh_impl, data, NULL);
}

static const struct wl_output_interface out_impl = { .release = noop_destroy };
static void bind_out1(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    struct mock_server *s = (struct mock_server *)data;
    struct wl_resource *r = wl_resource_create(c, &wl_output_interface, ver < 4 ? ver : 4, id);
    wl_resource_set_implementation(r, &out_impl, s, NULL);
    s->out1_res = r;
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT, 1920, 1080, 60000);
    if (ver >= 2) wl_output_send_done(r);
}
static void bind_out2(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    struct mock_server *s = (struct mock_server *)data;
    struct wl_resource *r = wl_resource_create(c, &wl_output_interface, ver < 4 ? ver : 4, id);
    wl_resource_set_implementation(r, &out_impl, s, NULL);
    s->out2_res = r;
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT, 1366, 768, 60000);
    if (ver >= 2) wl_output_send_done(r);
}

static int on_tick(void *data) {
    struct mock_server *s = (struct mock_server *)data;
    ++s->step_ticks;
    if (s->step == 0 && s->ls1 && s->ls1_configured && s->step_ticks >= 4) {
        fprintf(stderr, "[mock] step 1: announcing output #2\n");
        s->out2_global = wl_global_create(s->dpy, &wl_output_interface, 4, s, bind_out2);
        s->step = 1;
        s->step_ticks = 0;
    } else if (s->step == 1 && s->ls2 && s->step_ticks >= 4) {
        fprintf(stderr, "[mock] step 2: removing output #1 while output #2 is UNCONFIGURED\n");
        wl_global_destroy(s->out1_global);
        s->out1_global = NULL;
        s->step = 2;
        s->step_ticks = 0;
    } else if (s->step == 2 && s->step_ticks >= 8) {
        fprintf(stderr, "[mock] result: ls1_destroyed=%d ls2_destroyed=%d\n",
                s->ls1_destroyed ? 1 : 0, s->ls2_destroyed ? 1 : 0);
        if (!s->ls1_destroyed) {
            fprintf(stderr, "FAIL: removed output #1 layer_surface was NOT destroyed\n");
            s->exit_code = 1;
        } else if (s->ls2_destroyed) {
            fprintf(stderr, "FAIL: unconfigured output #2 layer_surface WAS wrongly destroyed when output #1 was removed!\n");
            s->exit_code = 2;
        } else {
            fprintf(stderr, "PASS: only removed output #1 was destroyed; unconfigured output #2 survived!\n");
            s->exit_code = 0;
        }
        s->done = true;
        return 0;
    } else if (s->step_ticks > 120) {
        fprintf(stderr, "FAIL: timed out in step=%d ls1=%p ls2=%p\n", s->step, (void*)s->ls1, (void*)s->ls2);
        s->exit_code = 3;
        s->done = true;
        return 0;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) return 9;
    const char *wp_bin = argv[1];
    struct mock_server s;
    memset(&s, 0, sizeof(s));
    s.dpy = wl_display_create();
    if (!s.dpy) return 10;
    wl_display_init_shm(s.dpy);
    wl_global_create(s.dpy, &wl_compositor_interface, 4, &s, bind_comp);
    wl_global_create(s.dpy, &zwlr_layer_shell_v1_interface, 4, &s, bind_lsh);
    s.out1_global = wl_global_create(s.dpy, &wl_output_interface, 4, &s, bind_out1);

    const char *sock = wl_display_add_socket_auto(s.dpy);
    if (!sock) return 11;

    pid_t pid = fork();
    if (pid == 0) {
        setenv("WAYLAND_DISPLAY", sock, 1);
        execl(wp_bin, wp_bin, (char *)NULL);
        _exit(127);
    }

    s.loop = wl_display_get_event_loop(s.dpy);
    struct wl_event_source *timer = wl_event_loop_add_timer(s.loop, on_tick, &s);
    wl_event_source_timer_update(timer, 50);
    while (!s.done) {
        wl_event_source_timer_update(timer, 50);
        wl_display_flush_clients(s.dpy);
        wl_event_loop_dispatch(s.loop, 50);
    }
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    wl_event_source_remove(timer);
    wl_display_destroy(s.dpy);
    return s.exit_code;
}
"""


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    wp_bin = Path(os.environ.get("TINEXUS_WALLPAPER_BIN", repo / "build/debug/bin/tinexus-wallpaper"))
    scanner = shutil.which("wayland-scanner")
    if not wp_bin.exists() or not scanner:
        print(f"SKIP: missing tinexus-wallpaper ({wp_bin}) or wayland-scanner", file=sys.stderr)
        return 77

    with tempfile.TemporaryDirectory(prefix="tx_wp_rm_") as tmp:
        tdir = Path(tmp)
        home = tdir / "home"
        rt = tdir / "rt"
        (home / ".config/tinexus").mkdir(parents=True)
        rt.mkdir(mode=0o700)
        gen = tdir / "gen"
        gen.mkdir()

        srcs = []
        for pname in ("xdg-shell", "wlr-layer-shell-unstable-v1"):
            xml = repo / f"protocols/{pname}.xml"
            hdr = gen / f"{pname}-protocol.h"
            src = gen / f"{pname}-protocol.c"
            subprocess.check_call([scanner, "server-header", str(xml), str(hdr)])
            subprocess.check_call([scanner, "private-code", str(xml), str(src)])
            srcs.append(str(src))

        s_src = tdir / "mock.c"
        s_bin = tdir / "mock"
        s_src.write_text(MOCK_SERVER_SRC, encoding="utf-8")
        subprocess.check_call(["cc", "-O1", "-o", str(s_bin), str(s_src), *srcs, f"-I{gen}", "-lwayland-server"])

        env = os.environ.copy()
        env.update({
            "HOME": str(home),
            "XDG_CONFIG_HOME": str(home / ".config"),
            "XDG_DATA_HOME": str(home / ".local/share"),
            "XDG_STATE_HOME": str(home / ".local/state"),
            "XDG_RUNTIME_DIR": str(rt),
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tdir}/no-dbus",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tdir}/no-session-dbus",
        })
        r = subprocess.run([str(s_bin), str(wp_bin)], env=env, timeout=15)
        return r.returncode


if __name__ == "__main__":
    raise SystemExit(main())
