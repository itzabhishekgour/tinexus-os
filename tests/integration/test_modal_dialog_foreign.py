#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""End-to-end nested tinexus-comp test for:
  1. xdg_wm_dialog_v1 + zxdg_exporter_v2 + zxdg_importer_v2 advertised
  2. Non-modal child does NOT block parent focus or close
  3. Modal child blocks parent focus and close; unset_modal unblocks immediately
  4. Cross-client xdg-foreign-v2 modal blocks parent; SIGKILL of modal client unblocks parent
"""

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]

CLIENT_SRC = r"""
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "xdg-dialog-v1-client-protocol.h"
#include "xdg-foreign-unstable-v2-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct wl_seat *g_seat = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct xdg_wm_dialog_v1 *g_wm_dlg = NULL;
static struct zxdg_exporter_v2 *g_exp = NULL;
static struct zxdg_importer_v2 *g_imp = NULL;
static struct zwlr_foreign_toplevel_manager_v1 *g_ftm = NULL;

struct fh_rec { struct zwlr_foreign_toplevel_handle_v1 *h; char app_id[64]; };
static struct fh_rec g_fhs[16];
static int g_fh_n = 0;

static bool g_parent_active = false, g_child_active = false, g_parent_closed = false;
static char g_exported_handle[128] = {0};

static struct zwlr_foreign_toplevel_handle_v1 *find_fh(const char *aid) {
    for (int i = g_fh_n - 1; i >= 0; --i) {
        if (strcmp(g_fhs[i].app_id, aid) == 0) return g_fhs[i].h;
    }
    return NULL;
}

static void fh_title(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *t) {(void)d;(void)h;(void)t;}
static void fh_app_id(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *aid) {
    struct fh_rec *r = d; (void)h; snprintf(r->app_id, sizeof(r->app_id), "%s", aid ? aid : "");
}
static void fh_oe(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_ol(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_state(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *st) {(void)d;(void)h;(void)st;}
static void fh_done(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_closed(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {
    struct fh_rec *r = d; (void)h; r->app_id[0] = 0;
}
static void fh_parent(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *p) {(void)d;(void)h;(void)p;}
static const struct zwlr_foreign_toplevel_handle_v1_listener fh_l = {
    fh_title, fh_app_id, fh_oe, fh_ol, fh_state, fh_done, fh_closed, fh_parent
};

static void ftm_top(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h) {
    (void)d;(void)m;
    if (g_fh_n < 16) {
        g_fhs[g_fh_n].h = h; g_fhs[g_fh_n].app_id[0] = 0;
        zwlr_foreign_toplevel_handle_v1_add_listener(h, &fh_l, &g_fhs[g_fh_n]);
        g_fh_n++;
    }
}
static void ftm_fin(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {(void)d;(void)m;}
static const struct zwlr_foreign_toplevel_manager_v1_listener ftm_l = { ftm_top, ftm_fin };

static void exp_handle(void *d, struct zxdg_exported_v2 *e, const char *handle) {
    (void)d;(void)e;
    snprintf(g_exported_handle, sizeof(g_exported_handle), "%s", handle ? handle : "");
}
static const struct zxdg_exported_v2_listener exp_l = { exp_handle };

static void reg_global(void *d, struct wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, "wl_compositor")) g_comp = wl_registry_bind(reg, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    else if (!strcmp(iface, "wl_shm")) g_shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, "wl_seat")) g_seat = wl_registry_bind(reg, name, &wl_seat_interface, 1);
    else if (!strcmp(iface, "xdg_wm_base")) g_wm = wl_registry_bind(reg, name, &xdg_wm_base_interface, ver < 2 ? ver : 2);
    else if (!strcmp(iface, "xdg_wm_dialog_v1")) g_wm_dlg = wl_registry_bind(reg, name, &xdg_wm_dialog_v1_interface, 1);
    else if (!strcmp(iface, "zxdg_exporter_v2")) g_exp = wl_registry_bind(reg, name, &zxdg_exporter_v2_interface, 1);
    else if (!strcmp(iface, "zxdg_importer_v2")) g_imp = wl_registry_bind(reg, name, &zxdg_importer_v2_interface, 1);
    else if (!strcmp(iface, "zwlr_foreign_toplevel_manager_v1")) {
        g_ftm = wl_registry_bind(reg, name, &zwlr_foreign_toplevel_manager_v1_interface, ver < 3 ? ver : 3);
        zwlr_foreign_toplevel_manager_v1_add_listener(g_ftm, &ftm_l, NULL);
    }
}
static void reg_rem(void *d, struct wl_registry *r, uint32_t n) {(void)d;(void)r;(void)n;}
static const struct wl_registry_listener reg_l = { reg_global, reg_rem };
static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t s) {(void)d; xdg_wm_base_pong(wm, s);}
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void surf_cfg(void *d, struct xdg_surface *s, uint32_t ser) {(void)d; xdg_surface_ack_configure(s, ser);}
static const struct xdg_surface_listener surf_l = { surf_cfg };
static void top_cfg(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    (void)t;(void)w;(void)h;
    bool act = false; uint32_t *x;
    wl_array_for_each(x, st) if (*x == XDG_TOPLEVEL_STATE_ACTIVATED) act = true;
    if (!strcmp((const char*)d, "parent")) g_parent_active = act;
    else g_child_active = act;
}
static void top_close(void *d, struct xdg_toplevel *t) {
    (void)t;
    if (!strcmp((const char*)d, "parent")) g_parent_closed = true;
}
static const struct xdg_toplevel_listener top_l = { top_cfg, top_close };

static struct wl_buffer *make_buf(int w, int h, uint32_t c) {
    int stride = w * 4, size = stride * h;
    char tmpl[] = "/tmp/txmodal-XXXXXX";
    int fd = mkstemp(tmpl); unlink(tmpl);
    if (ftruncate(fd, size) < 0) { close(fd); return NULL; }
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i) px[i] = c;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool); close(fd);
    return buf;
}

static void sync2(struct wl_display *dpy) { wl_display_roundtrip(dpy); wl_display_roundtrip(dpy); }

static int run_foreign_child(const char *handle) {
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 10;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    sync2(dpy);
    if (!g_comp || !g_shm || !g_wm || !g_wm_dlg || !g_imp) return 11;
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    struct wl_surface *cs = wl_compositor_create_surface(g_comp);
    struct xdg_surface *cxs = xdg_wm_base_get_xdg_surface(g_wm, cs);
    struct xdg_toplevel *ct = xdg_surface_get_toplevel(cxs);
    xdg_surface_add_listener(cxs, &surf_l, "child");
    xdg_toplevel_add_listener(ct, &top_l, "child");
    xdg_toplevel_set_app_id(ct, "tx-foreign-modal");
    xdg_toplevel_set_title(ct, "Foreign Modal");
    struct zxdg_imported_v2 *imp = zxdg_importer_v2_import_toplevel(g_imp, handle);
    zxdg_imported_v2_set_parent_of(imp, cs);
    struct xdg_dialog_v1 *dlg = xdg_wm_dialog_v1_get_xdg_dialog(g_wm_dlg, ct);
    xdg_dialog_v1_set_modal(dlg);
    wl_surface_commit(cs); sync2(dpy);
    wl_surface_attach(cs, make_buf(280, 180, 0xFFCC4444), 0, 0);
    wl_surface_commit(cs); sync2(dpy);
    while (wl_display_dispatch(dpy) >= 0) {}
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--foreign-child")) {
        return run_foreign_child(argv[2]);
    }
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "connect failed\n"); return 1; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    sync2(dpy);
    if (!g_wm_dlg || !g_exp || !g_imp || !g_ftm || !g_seat) {
        fprintf(stderr, "FAIL: missing globals dlg=%p exp=%p imp=%p ftm=%p seat=%p\n",
                (void*)g_wm_dlg, (void*)g_exp, (void*)g_imp, (void*)g_ftm, (void*)g_seat);
        return 2;
    }
    printf("OK: globals xdg_wm_dialog_v1 + zxdg_exporter_v2 + zxdg_importer_v2 present\n");
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    // Create parent
    struct wl_surface *ps = wl_compositor_create_surface(g_comp);
    struct xdg_surface *pxs = xdg_wm_base_get_xdg_surface(g_wm, ps);
    struct xdg_toplevel *pt = xdg_surface_get_toplevel(pxs);
    xdg_surface_add_listener(pxs, &surf_l, "parent");
    xdg_toplevel_add_listener(pt, &top_l, "parent");
    xdg_toplevel_set_app_id(pt, "tx-parent");
    xdg_toplevel_set_title(pt, "Parent");
    wl_surface_commit(ps); sync2(dpy);
    wl_surface_attach(ps, make_buf(600, 400, 0xFF204080), 0, 0);
    wl_surface_commit(ps); sync2(dpy);
    struct zwlr_foreign_toplevel_handle_v1 *pfh = find_fh("tx-parent");
    if (!pfh) { fprintf(stderr, "FAIL: no parent foreign handle\n"); return 3; }

    // Case 1: NON-MODAL child (like About box) must NOT block parent focus or close
    struct wl_surface *cs = wl_compositor_create_surface(g_comp);
    struct xdg_surface *cxs = xdg_wm_base_get_xdg_surface(g_wm, cs);
    struct xdg_toplevel *ct = xdg_surface_get_toplevel(cxs);
    xdg_surface_add_listener(cxs, &surf_l, "child");
    xdg_toplevel_add_listener(ct, &top_l, "child");
    xdg_toplevel_set_app_id(ct, "tx-nonmodal");
    xdg_toplevel_set_parent(ct, pt);
    wl_surface_commit(cs); sync2(dpy);
    wl_surface_attach(cs, make_buf(300, 200, 0xFF44AA44), 0, 0);
    wl_surface_commit(cs); sync2(dpy);

    g_parent_closed = false;
    zwlr_foreign_toplevel_handle_v1_activate(pfh, g_seat);
    sync2(dpy);
    if (!g_parent_active) { fprintf(stderr, "FAIL: non-modal child blocked parent focus\n"); return 4; }
    zwlr_foreign_toplevel_handle_v1_close(pfh);
    sync2(dpy);
    if (!g_parent_closed) { fprintf(stderr, "FAIL: non-modal child blocked parent close\n"); return 5; }
    printf("OK: non-modal child does not block parent focus or close\n");

    // Case 2: MODAL child blocks parent focus and close; unset_modal unblocks immediately
    struct xdg_dialog_v1 *dlg = xdg_wm_dialog_v1_get_xdg_dialog(g_wm_dlg, ct);
    xdg_dialog_v1_set_modal(dlg);
    wl_surface_commit(cs); sync2(dpy);

    g_parent_closed = false;
    zwlr_foreign_toplevel_handle_v1_activate(pfh, g_seat);
    sync2(dpy);
    if (g_parent_active || !g_child_active) {
        fprintf(stderr, "FAIL: modal child did not block parent focus (parent=%d child=%d)\n", g_parent_active, g_child_active);
        return 6;
    }
    zwlr_foreign_toplevel_handle_v1_close(pfh);
    sync2(dpy);
    if (g_parent_closed) { fprintf(stderr, "FAIL: modal child did not block parent close\n"); return 7; }
    printf("OK: modal child blocks parent focus and close\n");

    xdg_dialog_v1_unset_modal(dlg);
    wl_surface_commit(cs); sync2(dpy);
    g_parent_closed = false;
    zwlr_foreign_toplevel_handle_v1_activate(pfh, g_seat);
    sync2(dpy);
    if (!g_parent_active) { fprintf(stderr, "FAIL: unset_modal did not unblock parent focus\n"); return 8; }
    zwlr_foreign_toplevel_handle_v1_close(pfh);
    sync2(dpy);
    if (!g_parent_closed) { fprintf(stderr, "FAIL: unset_modal did not unblock parent close\n"); return 9; }
    printf("OK: unset_modal immediately unblocks parent\n");

    xdg_dialog_v1_destroy(dlg);
    xdg_toplevel_destroy(ct); xdg_surface_destroy(cxs); wl_surface_destroy(cs);
    sync2(dpy);

    // Case 3: Cross-client xdg-foreign-v2 modal child + SIGKILL recovery
    struct zxdg_exported_v2 *exp = zxdg_exporter_v2_export_toplevel(g_exp, ps);
    zxdg_exported_v2_add_listener(exp, &exp_l, NULL);
    sync2(dpy);
    if (!g_exported_handle[0]) { fprintf(stderr, "FAIL: empty exported handle\n"); return 12; }

    pid_t pid = fork();
    if (pid == 0) {
        execl(argv[0], argv[0], "--foreign-child", g_exported_handle, (char*)NULL);
        _exit(127);
    }
    // Wait for foreign child surface to appear in foreign-toplevel list
    for (int i = 0; i < 40 && !find_fh("tx-foreign-modal"); ++i) {
        usleep(25000);
        wl_display_roundtrip(dpy);
    }
    if (!find_fh("tx-foreign-modal")) {
        kill(pid, SIGKILL); waitpid(pid, NULL, 0);
        fprintf(stderr, "FAIL: foreign modal child never mapped\n");
        return 13;
    }
    sync2(dpy);
    g_parent_closed = false;
    zwlr_foreign_toplevel_handle_v1_activate(pfh, g_seat);
    sync2(dpy);
    if (g_parent_active) {
        kill(pid, SIGKILL); waitpid(pid, NULL, 0);
        fprintf(stderr, "FAIL: cross-client foreign modal did not block parent focus\n");
        return 14;
    }
    zwlr_foreign_toplevel_handle_v1_close(pfh);
    sync2(dpy);
    if (g_parent_closed) {
        kill(pid, SIGKILL); waitpid(pid, NULL, 0);
        fprintf(stderr, "FAIL: cross-client foreign modal did not block parent close\n");
        return 15;
    }
    printf("OK: cross-client xdg-foreign-v2 modal blocks parent focus and close\n");

    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    usleep(80000);
    sync2(dpy);

    g_parent_closed = false;
    zwlr_foreign_toplevel_handle_v1_activate(pfh, g_seat);
    sync2(dpy);
    if (!g_parent_active) { fprintf(stderr, "FAIL: parent remained blocked after SIGKILL of modal child\n"); return 16; }
    zwlr_foreign_toplevel_handle_v1_close(pfh);
    sync2(dpy);
    if (!g_parent_closed) { fprintf(stderr, "FAIL: parent close remained blocked after SIGKILL of modal child\n"); return 17; }
    printf("OK: SIGKILL of foreign modal child unblocks parent immediately\n");

    zxdg_exported_v2_destroy(exp);
    wl_display_disconnect(dpy);
    return 0;
}
"""


def main():
    comp_bin = Path(os.environ.get("TINEXUS_COMP_BIN", str(REPO_ROOT / "build/debug/bin/tinexus-comp")))
    if not comp_bin.exists():
        print(f"SKIP: {comp_bin} not found")
        return 77
    scanner = shutil.which("wayland-scanner")
    cc = shutil.which("gcc")
    if not scanner or not cc:
        print("SKIP: wayland-scanner or gcc missing")
        return 77

    dialog_xml = Path("/usr/share/wayland-protocols/staging/xdg-dialog/xdg-dialog-v1.xml")
    foreign_xml = Path("/usr/share/wayland-protocols/unstable/xdg-foreign/xdg-foreign-unstable-v2.xml")
    proto_dir = comp_bin.parent.parent / "protocols"
    if not dialog_xml.exists() or not foreign_xml.exists() or not (proto_dir / "xdg-shell-client-protocol.h").exists():
        print("SKIP: required protocol XMLs or generated headers missing")
        return 77

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        os.chmod(tmp, 0o700)
        for sub in ("home", "cfg", "data", "state", "gen"):
            (tmp / sub).mkdir()
        gen = tmp / "gen"
        subprocess.run([scanner, "client-header", str(dialog_xml), str(gen / "xdg-dialog-v1-client-protocol.h")], check=True)
        subprocess.run([scanner, "private-code", str(dialog_xml), str(gen / "xdg-dialog-v1-protocol.c")], check=True)
        subprocess.run([scanner, "client-header", str(foreign_xml), str(gen / "xdg-foreign-unstable-v2-client-protocol.h")], check=True)
        subprocess.run([scanner, "private-code", str(foreign_xml), str(gen / "xdg-foreign-unstable-v2-protocol.c")], check=True)

        cfile = tmp / "client.c"
        cfile.write_text(CLIENT_SRC, encoding="utf-8")
        client_bin = tmp / "client"
        wl_flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "wayland-client"], text=True).split()
        subprocess.run(
            [
                cc, "-O2", str(cfile),
                str(proto_dir / "xdg-shell-protocol.c"),
                str(proto_dir / "wlr-foreign-toplevel-management-unstable-v1-protocol.c"),
                str(gen / "xdg-dialog-v1-protocol.c"),
                str(gen / "xdg-foreign-unstable-v2-protocol.c"),
                f"-I{proto_dir}", f"-I{gen}",
                *wl_flags,
                "-o", str(client_bin),
            ],
            check=True,
        )

        comp_env = {
            "PATH": "/usr/bin:/bin",
            "HOME": str(tmp / "home"),
            "XDG_CONFIG_HOME": str(tmp / "cfg"),
            "XDG_DATA_HOME": str(tmp / "data"),
            "XDG_STATE_HOME": str(tmp / "state"),
            "XDG_RUNTIME_DIR": str(tmp),
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_LIBINPUT_NO_DEVICES": "1",
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tmp / 'no-such-system-bus'}",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp / 'no-such-session-bus'}",
        }
        comp_log = tmp / "comp.log"
        with comp_log.open("w", encoding="utf-8") as lf:
            comp = subprocess.Popen([str(comp_bin)], env=comp_env, stdout=lf, stderr=subprocess.STDOUT)
            try:
                sock = tmp / "wayland-0"
                for _ in range(50):
                    if sock.exists():
                        break
                    time.sleep(0.05)
                assert sock.exists(), f"tinexus-comp failed to create wayland-0:\n{comp_log.read_text()}"
                res = subprocess.run(
                    [str(client_bin)],
                    env={**comp_env, "WAYLAND_DISPLAY": "wayland-0"},
                    capture_output=True,
                    text=True,
                    timeout=15,
                )
                print(res.stdout, end="")
                if res.returncode != 0:
                    print(res.stderr, file=sys.stderr)
                    print("--- COMP LOG ---", file=sys.stderr)
                    print(comp_log.read_text(encoding="utf-8")[-3000:], file=sys.stderr)
                    return res.returncode
            finally:
                comp.terminate()
                try:
                    comp_rc = comp.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    comp.kill()
                    comp_rc = comp.wait()
                assert comp_rc == 0, f"tinexus-comp exited with {comp_rc}:\n{comp_log.read_text(encoding='utf-8', errors='replace')[-2000:]}"
    return 0


if __name__ == "__main__":
    sys.exit(main())
