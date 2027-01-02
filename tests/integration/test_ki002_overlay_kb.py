#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-002: only trusted first-party binaries get EXCLUSIVE keyboard on OVERLAY layer surfaces."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

CLIENT_C = r"""
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct wl_seat *g_seat = NULL;
static struct zwlr_layer_shell_v1 *g_ls = NULL;
static struct wl_keyboard *g_kbd = NULL;
static int g_configured = 0;
static int g_got_kb = 0;

static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t s) { (void)d;(void)k;(void)f;(void)s; if (fd >= 0) close(fd); }
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *sf, struct wl_array *keys) {
    (void)d;(void)k;(void)ser;(void)sf;(void)keys;
    g_got_kb = 1;
}
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *sf) { (void)d;(void)k;(void)ser;(void)sf; }
static void kb_key(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t t, uint32_t key, uint32_t st) { (void)d;(void)k;(void)ser;(void)t;(void)key;(void)st; }
static void kb_mod(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t dep, uint32_t lat, uint32_t lck, uint32_t grp) { (void)d;(void)k;(void)ser;(void)dep;(void)lat;(void)lck;(void)grp; }
static void kb_rep(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) { (void)d;(void)k;(void)r;(void)dl; }
static const struct wl_keyboard_listener kb_l = { kb_keymap, kb_enter, kb_leave, kb_key, kb_mod, kb_rep };

static void seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g_kbd) {
        g_kbd = wl_seat_get_keyboard(s);
        wl_keyboard_add_listener(g_kbd, &kb_l, NULL);
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) { (void)d;(void)s;(void)n; }
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };

static void ls_cfg(void *d, struct zwlr_layer_surface_v1 *s, uint32_t ser, uint32_t w, uint32_t h) {
    (void)d;(void)w;(void)h;
    zwlr_layer_surface_v1_ack_configure(s, ser);
    g_configured = 1;
}
static void ls_closed(void *d, struct zwlr_layer_surface_v1 *s) { (void)d;(void)s; }
static const struct zwlr_layer_surface_v1_listener ls_l = { ls_cfg, ls_closed };

static void reg_add(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d; (void)ver;
    if (strcmp(iface, wl_compositor_interface.name) == 0)
        g_comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (strcmp(iface, wl_shm_interface.name) == 0)
        g_shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (strcmp(iface, wl_seat_interface.name) == 0) {
        g_seat = wl_registry_bind(r, name, &wl_seat_interface, 5);
        wl_seat_add_listener(g_seat, &seat_l, NULL);
    } else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0)
        g_ls = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 2);
}
static void reg_rm(void *d, struct wl_registry *r, uint32_t n) { (void)d;(void)r;(void)n; }
static const struct wl_registry_listener reg_l = { reg_add, reg_rm };

int main(int argc, char **argv) {
    const char *ns = (argc >= 2) ? argv[1] : "untrusted-overlay";
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 2;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (!g_comp || !g_shm || !g_ls) return 3;

    struct wl_surface *surf = wl_compositor_create_surface(g_comp);
    struct zwlr_layer_surface_v1 *ls = zwlr_layer_shell_v1_get_layer_surface(
        g_ls, surf, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ns);
    zwlr_layer_surface_v1_add_listener(ls, &ls_l, NULL);
    zwlr_layer_surface_v1_set_size(ls, 240, 200);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        ls, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    wl_surface_commit(surf);
    while (!g_configured) {
        if (wl_display_dispatch(dpy) < 0) return 4;
    }

    int stride = 240 * 4;
    int size = stride * 200;
    char tmpl[] = "/tmp/ki002-shm-XXXXXX";
    int fd = mkstemp(tmpl);
    unlink(tmpl);
    if (fd < 0 || ftruncate(fd, size) != 0) return 5;
    void *mem = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) return 6;
    memset(mem, 0x80, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, 240, 200, stride, WL_SHM_FORMAT_ARGB8888);
    int frames = (argc >= 3) ? atoi(argv[2]) : 1;
    int rerequest = (argc >= 4) ? atoi(argv[3]) : 0;
    for (int f = 0; f < frames; ++f) {
        wl_surface_attach(surf, buf, 0, 0);
        wl_surface_damage(surf, 0, 0, 240, 200);
        wl_surface_commit(surf);
        wl_display_roundtrip(dpy);
        usleep(10000);
    }
    if (rerequest) {
        zwlr_layer_surface_v1_set_keyboard_interactivity(
            ls, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
        wl_surface_attach(surf, buf, 0, 0);
        wl_surface_commit(surf);
        wl_display_roundtrip(dpy);
        zwlr_layer_surface_v1_set_keyboard_interactivity(
            ls, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
        for (int f = 0; f < 4; ++f) {
            wl_surface_attach(surf, buf, 0, 0);
            wl_surface_commit(surf);
            wl_display_roundtrip(dpy);
            usleep(10000);
        }
    }

    for (int i = 0; i < 6; ++i) {
        wl_display_roundtrip(dpy);
        usleep(25000);
    }
    printf("GOT_KB=%d\n", g_got_kb);
    fflush(stdout);
    wl_buffer_destroy(buf);
    wl_shm_pool_destroy(pool);
    munmap(mem, size);
    close(fd);
    return 0;
}
"""


def main() -> int:
    comp_bin = Path(sys.argv[1]) if len(sys.argv) >= 2 else Path(os.environ.get("TINEXUS_COMP_BIN", ""))
    proto_dir = Path(os.environ.get("TINEXUS_PROTO_DIR") or (comp_bin.parent.parent / "protocols"))
    if not comp_bin.exists() or not (proto_dir / "wlr-layer-shell-unstable-v1-client-protocol.h").exists():
        print("SKIP: compositor binary or protocol headers missing")
        return 77
    if not shutil.which("gcc"):
        print("SKIP: gcc missing")
        return 77

    tmp = Path(tempfile.mkdtemp(prefix="tinexus-ki002-"))
    comp = None
    try:
        for sub in ("bin", "rt", "home", "cfg"):
            (tmp / sub).mkdir(mode=0o700)
        iso_comp = tmp / "bin" / comp_bin.name
        shutil.copy2(comp_bin, iso_comp)

        cli_c = tmp / "client.c"
        cli_base = tmp / "rogue_overlay"
        cli_c.write_text(CLIENT_C, encoding="utf-8")
        subprocess.run(
            [
                "gcc", "-O2", str(cli_c),
                str(proto_dir / "wlr-layer-shell-unstable-v1-protocol.c"),
                str(proto_dir / "xdg-shell-protocol.c"),
                f"-I{proto_dir}", "-lwayland-client", "-o", str(cli_base),
            ],
            check=True,
        )

        # Copy client under each trusted first-party executable name in the isolated comp dir
        trusted_unlocked = [
            ("tinexus-polkit-agent", "tinexus-polkit-agent", True),
            ("tinexus-screencast-chooser", "tinexus-screencast-chooser", True),
            ("tinexus-launcher", "tinexus-launcher", True),
            ("tinexus-shell", "tinexus-shell", True),
        ]
        for exe_name, _, _ in trusted_unlocked:
            shutil.copy2(cli_base, tmp / "bin" / exe_name)

        env = os.environ.copy()
        env.update({
            "XDG_RUNTIME_DIR": str(tmp / "rt"),
            "HOME": str(tmp / "home"),
            "XDG_CONFIG_HOME": str(tmp / "cfg"),
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_LIBINPUT_NO_DEVICES": "1",
            "TINEXUS_NO_XWAYLAND": "1",
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tmp / 'no-sys-bus'}",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp / 'no-ses-bus'}",
            "LIBSEAT_BACKEND": "noop",
        })
        comp_log = tmp / "comp.log"
        with comp_log.open("w", encoding="utf-8") as lf:
            comp = subprocess.Popen([str(iso_comp)], env=env, stdout=lf, stderr=subprocess.STDOUT)
            wl_sock = tmp / "rt" / "wayland-0"
            deadline = time.monotonic() + 8.0
            while time.monotonic() < deadline and not wl_sock.exists():
                time.sleep(0.05)
            assert wl_sock.exists(), f"comp failed:\n{comp_log.read_text()}"
            cenv = dict(env, WAYLAND_DISPLAY="wayland-0")

            # 1. Untrusted client must be downgraded to ON_DEMAND (must NOT get exclusive focus)
            # Send 8 buffer commits + one ON_DEMAND -> EXCLUSIVE transition (4 commits)
            # to verify KI-104: downgrade happens/logs strictly on transition (2x, not 13x).
            r_untrusted = subprocess.run(
                [str(cli_base), "evil-overlay", "8", "1"], env=cenv, capture_output=True, text=True, timeout=5, check=True
            )
            got_untrusted = r_untrusted.stdout.strip()
            if got_untrusted != "GOT_KB=0":
                print(f"FAIL: untrusted OVERLAY client got exclusive keyboard focus ({got_untrusted})", file=sys.stderr)
                return 1

            # 2. Each trusted unlocked first-party client must receive keyboard focus without downgrade
            for exe_name, ns, expect_kb in trusted_unlocked:
                res = subprocess.run(
                    [str(tmp / "bin" / exe_name), ns], env=cenv, capture_output=True, text=True, timeout=5, check=True
                )
                got = res.stdout.strip()
                if expect_kb and got != "GOT_KB=1":
                    print(f"FAIL: trusted client {exe_name} did not get keyboard focus ({got})", file=sys.stderr)
                    return 1

        log_txt = comp_log.read_text(encoding="utf-8", errors="replace")
        evil_downgrades = log_txt.count("Downgrading OVERLAY exclusive keyboard focus to on-demand for 'evil-overlay'")
        if evil_downgrades != 2:
            print(
                f"FAIL: expected exactly 2 downgrade logs for 'evil-overlay' (initial + re-request transition), got {evil_downgrades}",
                file=sys.stderr,
            )
            return 1
        for exe_name, _, _ in trusted_unlocked:
            if f"for '{exe_name}'" in log_txt:
                print(f"FAIL: trusted client {exe_name} was unexpectedly downgraded", file=sys.stderr)
                return 1

        print("PASS: test_ki002_overlay_kb")
        return 0
    finally:
        if comp is not None and comp.poll() is None:
            comp.terminate()
            try:
                comp_rc = comp.wait(timeout=5)
            except subprocess.TimeoutExpired:
                comp.kill()
                comp_rc = comp.wait(timeout=2)
            assert comp_rc == 0, f"tinexus-comp exited with {comp_rc}"
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
