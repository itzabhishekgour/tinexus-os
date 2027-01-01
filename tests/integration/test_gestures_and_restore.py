#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Isolated headless tinexus-comp integration test for gestures & app restore:
  1. comp-ctl.sock exact restore of minimized window -> OK, minimized=0, activated=1
  2. comp-ctl.sock no-match query -> MISS (fallback to spawn)
  3. StartupWMClass exact match works; substring match returns MISS
  4. Multiple windows of same app -> restores MRU window
  5. Opening a second window (New Window action) creates a 2nd independent toplevel
  6. show_desktop (3-down), open new app, restore_desktop (3-up):
     old windows return behind new app; new app stays activated
  7. show_desktop (3-down), open new app, show_desktop again, restore_desktop:
     all windows return (merge behavior)
  8. Fullscreen window minimized by show_desktop returns fullscreen on restore_desktop
  9. restore_desktop with empty snapshot is a no-op
 10. Settings --page forwarding + unminimize/focus (when tinexus-settings-ui is built)
"""

import os
import shutil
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
#include <errno.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct wl_seat *g_seat = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct zwlr_foreign_toplevel_manager_v1 *g_ftm = NULL;

struct fh_rec {
    struct zwlr_foreign_toplevel_handle_v1 *h;
    char app_id[128];
    char title[128];
    bool activated;
    bool minimized;
    bool fullscreen;
    bool closed;
};
static struct fh_rec g_fhs[32];
static int g_fh_n = 0;

struct win_obj {
    struct wl_surface *s;
    struct xdg_surface *xs;
    struct xdg_toplevel *t;
};

static void fh_title(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *t) {
    struct fh_rec *r = d; (void)h;
    snprintf(r->title, sizeof(r->title), "%s", t ? t : "");
}
static void fh_app_id(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *aid) {
    struct fh_rec *r = d; (void)h;
    snprintf(r->app_id, sizeof(r->app_id), "%s", aid ? aid : "");
}
static void fh_oe(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_ol(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_state(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *st) {
    struct fh_rec *r = d; (void)h;
    r->activated = false;
    r->minimized = false;
    r->fullscreen = false;
    uint32_t *x;
    wl_array_for_each(x, st) {
        if (*x == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED) r->activated = true;
        if (*x == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED) r->minimized = true;
        if (*x == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_FULLSCREEN) r->fullscreen = true;
    }
}
static void fh_done(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_closed(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {
    struct fh_rec *r = d; (void)h;
    r->closed = true;
}
static void fh_parent(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *p) {(void)d;(void)h;(void)p;}
static const struct zwlr_foreign_toplevel_handle_v1_listener fh_l = {
    fh_title, fh_app_id, fh_oe, fh_ol, fh_state, fh_done, fh_closed, fh_parent
};

static void ftm_top(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h) {
    (void)d;(void)m;
    if (g_fh_n < 32) {
        memset(&g_fhs[g_fh_n], 0, sizeof(g_fhs[g_fh_n]));
        g_fhs[g_fh_n].h = h;
        zwlr_foreign_toplevel_handle_v1_add_listener(h, &fh_l, &g_fhs[g_fh_n]);
        g_fh_n++;
    }
}
static void ftm_fin(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {(void)d;(void)m;}
static const struct zwlr_foreign_toplevel_manager_v1_listener ftm_l = { ftm_top, ftm_fin };

static void reg_global(void *d, struct wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, "wl_compositor")) g_comp = wl_registry_bind(reg, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    else if (!strcmp(iface, "wl_shm")) g_shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, "wl_seat")) g_seat = wl_registry_bind(reg, name, &wl_seat_interface, 1);
    else if (!strcmp(iface, "xdg_wm_base")) g_wm = wl_registry_bind(reg, name, &xdg_wm_base_interface, ver < 2 ? ver : 2);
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
static void top_cfg(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {(void)d;(void)t;(void)w;(void)h;(void)st;}
static void top_close(void *d, struct xdg_toplevel *t) {(void)d;(void)t;}
static const struct xdg_toplevel_listener top_l = { top_cfg, top_close };

static struct wl_buffer *make_buf(int w, int h, uint32_t color) {
    int stride = w * 4, sz = stride * h;
    int fd = memfd_create("tx-test", MFD_CLOEXEC);
    if (ftruncate(fd, sz) != 0) { close(fd); return NULL; }
    uint32_t *px = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i) px[i] = color;
    munmap(px, sz);
    struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, sz);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return buf;
}

static void sync_n(struct wl_display *dpy, int n) {
    for (int i = 0; i < n; ++i) {
        usleep(20000);
        wl_display_roundtrip(dpy);
    }
}

static struct fh_rec *find_by_title(const char *title) {
    for (int i = g_fh_n - 1; i >= 0; --i) {
        if (!g_fhs[i].closed && strcmp(g_fhs[i].title, title) == 0) return &g_fhs[i];
    }
    return NULL;
}

static int count_by_app_prefix(const char *aid) {
    int n = 0;
    for (int i = 0; i < g_fh_n; ++i) {
        if (!g_fhs[i].closed && strcasestr(g_fhs[i].app_id, aid) != NULL) ++n;
    }
    return n;
}

static struct fh_rec *find_by_app_prefix(const char *aid) {
    for (int i = g_fh_n - 1; i >= 0; --i) {
        if (!g_fhs[i].closed && strcasestr(g_fhs[i].app_id, aid) != NULL) return &g_fhs[i];
    }
    return NULL;
}

static struct win_obj create_win(struct wl_display *dpy, const char *app_id, const char *title, uint32_t color) {
    struct win_obj w;
    w.s = wl_compositor_create_surface(g_comp);
    w.xs = xdg_wm_base_get_xdg_surface(g_wm, w.s);
    w.t = xdg_surface_get_toplevel(w.xs);
    xdg_surface_add_listener(w.xs, &surf_l, NULL);
    xdg_toplevel_add_listener(w.t, &top_l, NULL);
    xdg_toplevel_set_app_id(w.t, app_id);
    xdg_toplevel_set_title(w.t, title);
    wl_surface_commit(w.s);
    sync_n(dpy, 2);
    wl_surface_attach(w.s, make_buf(400, 300, color), 0, 0);
    wl_surface_commit(w.s);
    sync_n(dpy, 3);
    return w;
}

static void destroy_win(struct wl_display *dpy, struct win_obj *w) {
    if (w->t) xdg_toplevel_destroy(w->t);
    if (w->xs) xdg_surface_destroy(w->xs);
    if (w->s) wl_surface_destroy(w->s);
    w->t = NULL; w->xs = NULL; w->s = NULL;
    sync_n(dpy, 3);
}

static bool send_fifo(const char *fifo_path, const char *cmd) {
    int fd = open(fifo_path, O_WRONLY | O_NONBLOCK);
    if (fd < 0) return false;
    ssize_t n = write(fd, cmd, strlen(cmd));
    close(fd);
    return n > 0;
}

static bool send_ctl_restore(const char *sock_path, const char *app_id, char *resp, size_t rsz) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, sock_path, sizeof(addr.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return false;
    }
    char req[300];
    snprintf(req, sizeof(req), "restore %s\n", app_id);
    ssize_t wn = send(fd, req, strlen(req), MSG_NOSIGNAL);
    if (wn <= 0) { close(fd); return false; }
    ssize_t rn = recv(fd, resp, rsz - 1, 0);
    close(fd);
    if (rn < 0) return false;
    resp[rn] = '\0';
    return true;
}

static int run_single_app_mode(struct wl_display *dpy, const char *app_bin, const char *match_prefix,
                               const char *label, const char *extra_arg1, const char *extra_arg2,
                               bool double_launch) {
    // Launch first process (and optionally a second immediately to test quick double-launch race).
    pid_t p1 = fork();
    if (p1 == 0) {
        execl(app_bin, app_bin, (char *)NULL);
        _exit(127);
    }
    pid_t p2 = -1;
    if (double_launch) {
        p2 = fork();
        if (p2 == 0) {
            execl(app_bin, app_bin, (char *)NULL);
            _exit(127);
        }
    }

    struct fh_rec *sf = NULL;
    for (int i = 0; i < 200; ++i) {
        usleep(50000);
        wl_display_roundtrip(dpy);
        sf = find_by_app_prefix(match_prefix);
        if (sf) break;
    }
    if (!sf) {
        fprintf(stderr, "FAIL: %s window never mapped\n", label);
        kill(p1, SIGTERM); waitpid(p1, NULL, 0);
        if (p2 > 0) { kill(p2, SIGKILL); waitpid(p2, NULL, 0); }
        return 20;
    }
    pid_t primary = p1;
    if (p2 > 0) {
        // Either p1 or p2 may win the SingleInstance flock in a 0 ms race;
        // verify the loser exits 0 quickly and the winner keeps exactly 1 window open.
        int st1 = 0, st2 = 0;
        pid_t loser = -1;
        int loser_st = 0;
        for (int i = 0; i < 60; ++i) {
            pid_t w1 = waitpid(p1, &st1, WNOHANG);
            if (w1 == p1) { loser = p1; loser_st = st1; primary = p2; break; }
            pid_t w2 = waitpid(p2, &st2, WNOHANG);
            if (w2 == p2) { loser = p2; loser_st = st2; primary = p1; break; }
            usleep(50000);
            wl_display_roundtrip(dpy);
        }
        if (loser < 0 || !WIFEXITED(loser_st) || WEXITSTATUS(loser_st) != 0) {
            fprintf(stderr, "FAIL: %s quick double-launch loser did not exit 0 (loser=%d st=%d)\n", label, (int)loser, loser_st);
            kill(p1, SIGTERM); waitpid(p1, NULL, 0);
            kill(p2, SIGKILL); waitpid(p2, NULL, 0);
            return 28;
        }
        sync_n(dpy, 5);
        int cnt = count_by_app_prefix(match_prefix);
        if (cnt != 1) {
            fprintf(stderr, "FAIL: %s quick double-launch created %d windows (expected 1)\n", label, cnt);
            kill(primary, SIGTERM); waitpid(primary, NULL, 0);
            return 29;
        }
        printf("OK: %s quick double launch keeps exactly 1 window\n", label);
    }

    zwlr_foreign_toplevel_handle_v1_set_minimized(sf->h);
    sync_n(dpy, 4);
    if (!sf->minimized) {
        fprintf(stderr, "FAIL: %s failed to minimize\n", label);
        kill(primary, SIGTERM); waitpid(primary, NULL, 0);
        return 21;
    }

    pid_t pid = fork();
    if (pid == 0) {
        if (extra_arg1 && extra_arg2) {
            execl(app_bin, app_bin, extra_arg1, extra_arg2, (char *)NULL);
        } else {
            execl(app_bin, app_bin, (char *)NULL);
        }
        _exit(127);
    }
    int status = 0;
    for (int i = 0; i < 60; ++i) {
        usleep(50000);
        wl_display_roundtrip(dpy);
        if (!sf->minimized && sf->activated) break;
    }
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "FAIL: %s relaunch failed status=%d\n", label, status);
        kill(primary, SIGTERM); waitpid(primary, NULL, 0);
        return 22;
    }
    sync_n(dpy, 3);
    int cnt = count_by_app_prefix(match_prefix);
    if (sf->minimized || !sf->activated || cnt != 1) {
        fprintf(stderr, "FAIL: %s relaunch did not restore 1 window (min=%d act=%d cnt=%d)\n",
                label, sf->minimized, sf->activated, cnt);
        kill(primary, SIGTERM); waitpid(primary, NULL, 0);
        return 23;
    }
    kill(primary, SIGTERM);
    waitpid(primary, NULL, 0);
    sync_n(dpy, 4);
    printf("OK: %s minimized then relaunched restores 1 window\n", label);
    return 0;
}

static int run_policy_mode(struct wl_display *dpy, const char *probe_bin) {
    // A. Chrome-like app (no SingleMainWindow=true): shared function MUST return false -> 2 windows
    struct win_obj c1 = create_win(dpy, "google-chrome", "Chrome-1", 0xFF2266AA);
    struct fh_rec *fc1 = find_by_title("Chrome-1");
    if (!fc1) { fprintf(stderr, "FAIL: Chrome-1 missing\n"); return 30; }
    zwlr_foreign_toplevel_handle_v1_set_minimized(fc1->h);
    sync_n(dpy, 4);
    int rc_chrome = system(NULL); (void)rc_chrome;
    pid_t pc = fork();
    if (pc == 0) {
        execl(probe_bin, probe_bin, "google-chrome", "/usr/bin/true", (char *)NULL);
        _exit(127);
    }
    int stc = 0;
    waitpid(pc, &stc, 0);
    if (!WIFEXITED(stc) || WEXITSTATUS(stc) != 1) {
        fprintf(stderr, "FAIL: expected shared helper to NOT restore google-chrome (status=%d)\n", stc);
        return 31;
    }
    struct win_obj c2 = create_win(dpy, "google-chrome", "Chrome-2", 0xFF4488CC);
    int chrome_cnt = count_by_app_prefix("google-chrome");
    if (chrome_cnt != 2 || !fc1->minimized) {
        fprintf(stderr, "FAIL: expected 2 google-chrome windows with first still minimized (cnt=%d c1min=%d)\n",
                chrome_cnt, fc1->minimized);
        return 32;
    }
    printf("OK: Chrome-like app does not intercept launch and opens 2 windows\n");
    destroy_win(dpy, &c2);
    destroy_win(dpy, &c1);

    // B. SingleMainWindow=true app: shared function MUST restore minimized window
    struct win_obj s1 = create_win(dpy, "SingleMainDemoWM", "SMW-1", 0xFF33AA66);
    struct fh_rec *fs1 = find_by_title("SMW-1");
    if (!fs1) { fprintf(stderr, "FAIL: SMW-1 missing\n"); return 33; }
    zwlr_foreign_toplevel_handle_v1_set_minimized(fs1->h);
    sync_n(dpy, 4);
    pid_t ps = fork();
    if (ps == 0) {
        execl(probe_bin, probe_bin, "single-main-demo", "/usr/bin/true", (char *)NULL);
        _exit(127);
    }
    int sts = 0;
    waitpid(ps, &sts, 0);
    sync_n(dpy, 4);
    if (!WIFEXITED(sts) || WEXITSTATUS(sts) != 0 || fs1->minimized || !fs1->activated) {
        fprintf(stderr, "FAIL: SingleMainWindow=true app did not restore (status=%d min=%d act=%d)\n",
                sts, fs1->minimized, fs1->activated);
        return 34;
    }
    printf("OK: SingleMainWindow=true app restores existing window\n");
    destroy_win(dpy, &s1);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) return 1;
    const char *fifo_path = argv[1];
    const char *ctl_sock = argv[2];
    const char *mode = (argc >= 4) ? argv[3] : "core";

    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "FAIL: wl_display_connect\n"); return 1; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    sync_n(dpy, 3);
    if (!g_comp || !g_shm || !g_wm || !g_seat || !g_ftm) {
        fprintf(stderr, "FAIL: missing globals\n");
        return 2;
    }
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    if (strcmp(mode, "policy") == 0 && argc >= 5) {
        int rc = run_policy_mode(dpy, argv[4]);
        wl_display_disconnect(dpy);
        return rc;
    }
    if (strcmp(mode, "settings") == 0 && argc >= 5) {
        int rc = run_single_app_mode(dpy, argv[4], "settings", "settings --page", "--page", "sound", false);
        wl_display_disconnect(dpy);
        return rc;
    }
    if (strcmp(mode, "about") == 0 && argc >= 5) {
        int rc = run_single_app_mode(dpy, argv[4], "about", "tinexus-about", NULL, NULL, true);
        wl_display_disconnect(dpy);
        return rc;
    }
    if (strcmp(mode, "monitor") == 0 && argc >= 5) {
        int rc = run_single_app_mode(dpy, argv[4], "monitor", "tinexus-monitor", NULL, NULL, true);
        wl_display_disconnect(dpy);
        return rc;
    }

    char resp[64];

    // 1. No-match query returns MISS
    if (!send_ctl_restore(ctl_sock, "nonexistent-app", resp, sizeof(resp)) || strncmp(resp, "MISS", 4) != 0) {
        fprintf(stderr, "FAIL: expected MISS for nonexistent-app, got '%s'\n", resp);
        return 3;
    }
    printf("OK: comp-ctl.sock no-match returns MISS\n");

    // 2. Minimized window plain relaunch restores it (exact app_id)
    struct win_obj w1 = create_win(dpy, "tx-alpha", "Alpha-1", 0xFF2244AA);
    struct fh_rec *f1 = find_by_title("Alpha-1");
    if (!f1) { fprintf(stderr, "FAIL: Alpha-1 handle missing\n"); return 4; }
    zwlr_foreign_toplevel_handle_v1_set_minimized(f1->h);
    sync_n(dpy, 4);
    if (!f1->minimized) { fprintf(stderr, "FAIL: Alpha-1 did not minimize\n"); return 5; }

    if (!send_ctl_restore(ctl_sock, "tx-alpha", resp, sizeof(resp)) || strncmp(resp, "OK", 2) != 0) {
        fprintf(stderr, "FAIL: expected OK restoring tx-alpha, got '%s'\n", resp);
        return 6;
    }
    sync_n(dpy, 4);
    if (f1->minimized || !f1->activated) {
        fprintf(stderr, "FAIL: Alpha-1 not restored+activated (min=%d act=%d)\n", f1->minimized, f1->activated);
        return 7;
    }
    printf("OK: minimized window restored and activated via comp-ctl.sock\n");

    // 3. Second window (New Window action) + MRU restore
    struct win_obj w2 = create_win(dpy, "tx-alpha", "Alpha-2", 0xFF3366CC);
    struct fh_rec *f2 = find_by_title("Alpha-2");
    if (!f2) { fprintf(stderr, "FAIL: Alpha-2 handle missing\n"); return 8; }
    // Focus Alpha-1, minimize Alpha-2 first (Alpha-1 stays focused/MRU), then minimize Alpha-1
    zwlr_foreign_toplevel_handle_v1_activate(f1->h, g_seat);
    sync_n(dpy, 3);
    zwlr_foreign_toplevel_handle_v1_set_minimized(f2->h);
    sync_n(dpy, 3);
    zwlr_foreign_toplevel_handle_v1_set_minimized(f1->h);
    sync_n(dpy, 4);
    if (!send_ctl_restore(ctl_sock, "tx-alpha", resp, sizeof(resp)) || strncmp(resp, "OK", 2) != 0) {
        fprintf(stderr, "FAIL: MRU restore tx-alpha failed\n");
        return 9;
    }
    sync_n(dpy, 4);
    if (f1->minimized || !f1->activated || !f2->minimized) {
        fprintf(stderr, "FAIL: MRU did not prefer Alpha-1 (a1 min=%d act=%d, a2 min=%d)\n",
                f1->minimized, f1->activated, f2->minimized);
        return 10;
    }
    printf("OK: multiple windows restore MRU window and keep other minimized\n");
    destroy_win(dpy, &w2);
    destroy_win(dpy, &w1);

    // 4. Exact StartupWMClass matching; reject substring
    struct win_obj wb = create_win(dpy, "DemoBrowserWM", "Demo-Win", 0xFF448844);
    struct fh_rec *fb = find_by_title("Demo-Win");
    if (!fb) { fprintf(stderr, "FAIL: Demo-Win missing\n"); return 11; }
    zwlr_foreign_toplevel_handle_v1_set_minimized(fb->h);
    sync_n(dpy, 4);
    if (!send_ctl_restore(ctl_sock, "demo", resp, sizeof(resp)) || strncmp(resp, "MISS", 4) != 0) {
        fprintf(stderr, "FAIL: substring 'demo' matched incorrectly: '%s'\n", resp);
        return 12;
    }
    if (!send_ctl_restore(ctl_sock, "demo-browser", resp, sizeof(resp)) || strncmp(resp, "OK", 2) != 0) {
        fprintf(stderr, "FAIL: StartupWMClass desktop_id 'demo-browser' failed: '%s'\n", resp);
        return 13;
    }
    sync_n(dpy, 4);
    if (fb->minimized || !fb->activated) {
        fprintf(stderr, "FAIL: Demo-Win did not restore via StartupWMClass\n");
        return 14;
    }
    printf("OK: exact StartupWMClass matching works and rejects substring\n");
    destroy_win(dpy, &wb);

    // 5. restore_desktop with empty snapshot is a no-op
    struct win_obj wm = create_win(dpy, "tx-manual", "Manual-Min", 0xFF884444);
    struct fh_rec *fm = find_by_title("Manual-Min");
    zwlr_foreign_toplevel_handle_v1_set_minimized(fm->h);
    sync_n(dpy, 3);
    send_fifo(fifo_path, "restore_desktop\n");
    sync_n(dpy, 4);
    if (!fm->minimized) {
        fprintf(stderr, "FAIL: empty restore_desktop unminimized manual window\n");
        return 15;
    }
    printf("OK: restore_desktop with empty snapshot is a no-op\n");
    destroy_win(dpy, &wm);

    // 6. 3-down -> open new app -> 3-up: old windows return behind new app (new keeps focus)
    struct win_obj o1 = create_win(dpy, "tx-old1", "Old-1", 0xFF222299);
    struct win_obj o2 = create_win(dpy, "tx-old2", "Old-2", 0xFF229922);
    struct fh_rec *fo1 = find_by_title("Old-1");
    struct fh_rec *fo2 = find_by_title("Old-2");
    send_fifo(fifo_path, "show_desktop\n");
    sync_n(dpy, 4);
    if (!fo1->minimized || !fo2->minimized) {
        fprintf(stderr, "FAIL: show_desktop did not minimize old windows (o1=%d o2=%d)\n", fo1->minimized, fo2->minimized);
        return 16;
    }
    struct win_obj nw = create_win(dpy, "tx-new", "New-App", 0xFF992222);
    struct fh_rec *fnw = find_by_title("New-App");
    send_fifo(fifo_path, "restore_desktop\n");
    sync_n(dpy, 5);
    if (fo1->minimized || fo2->minimized || fnw->minimized || !fnw->activated) {
        fprintf(stderr, "FAIL: restore behind new app failed (o1min=%d o2min=%d nwmin=%d nwact=%d)\n",
                fo1->minimized, fo2->minimized, fnw->minimized, fnw->activated);
        return 17;
    }
    printf("OK: 3-down, open new app, 3-up restores old windows and keeps new app focused\n");

    // 7. 3-down -> open new app -> 3-down (merge) -> 3-up: ALL windows return
    send_fifo(fifo_path, "show_desktop\n");
    sync_n(dpy, 4);
    struct win_obj n2 = create_win(dpy, "tx-new2", "New-App-2", 0xFF999922);
    struct fh_rec *fn2 = find_by_title("New-App-2");
    send_fifo(fifo_path, "show_desktop\n");
    sync_n(dpy, 4);
    if (!fo1->minimized || !fo2->minimized || !fnw->minimized || !fn2->minimized) {
        fprintf(stderr, "FAIL: second show_desktop did not minimize all\n");
        return 18;
    }
    send_fifo(fifo_path, "restore_desktop\n");
    sync_n(dpy, 5);
    if (fo1->minimized || fo2->minimized || fnw->minimized || fn2->minimized) {
        fprintf(stderr, "FAIL: merged restore_desktop missed a window (o1=%d o2=%d nw=%d n2=%d)\n",
                fo1->minimized, fo2->minimized, fnw->minimized, fn2->minimized);
        return 19;
    }
    printf("OK: 3-down, open new app, 3-down (merge), 3-up restores all windows\n");
    destroy_win(dpy, &n2);
    destroy_win(dpy, &nw);
    destroy_win(dpy, &o2);
    destroy_win(dpy, &o1);

    // 8. Fullscreen window minimized by show_desktop returns fullscreen on restore_desktop
    struct win_obj wf = create_win(dpy, "tx-fs", "FS-Win", 0xFF553388);
    struct fh_rec *ff = find_by_title("FS-Win");
    send_fifo(fifo_path, "fullscreen\n");
    sync_n(dpy, 4);
    if (!ff->fullscreen) {
        fprintf(stderr, "FAIL: FS-Win did not enter fullscreen\n");
        return 24;
    }
    send_fifo(fifo_path, "show_desktop\n");
    sync_n(dpy, 4);
    if (!ff->minimized) {
        fprintf(stderr, "FAIL: show_desktop did not minimize fullscreen window\n");
        return 25;
    }
    send_fifo(fifo_path, "restore_desktop\n");
    sync_n(dpy, 5);
    if (ff->minimized || !ff->fullscreen) {
        fprintf(stderr, "FAIL: fullscreen state lost on restore (min=%d fs=%d)\n", ff->minimized, ff->fullscreen);
        return 26;
    }
    printf("OK: fullscreen window minimized by show_desktop returns fullscreen\n");
    destroy_win(dpy, &wf);

    wl_display_disconnect(dpy);
    return 0;
}
"""


def main():
    comp_bin = Path(os.environ.get("TINEXUS_COMP_BIN", str(REPO_ROOT / "build/debug/bin/tinexus-comp")))
    settings_bin = Path(os.environ.get("TINEXUS_SETTINGS_BIN", str(REPO_ROOT / "build/debug/bin/tinexus-settings-ui")))
    about_bin = Path(os.environ.get("TINEXUS_ABOUT_BIN", str(REPO_ROOT / "build/debug/bin/tinexus-about")))
    monitor_bin = Path(os.environ.get("TINEXUS_MONITOR_BIN", str(REPO_ROOT / "build/debug/bin/tinexus-monitor")))
    if not comp_bin.exists():
        print(f"SKIP: {comp_bin} not found")
        return 77
    cc = shutil.which("gcc")
    cxx = shutil.which("g++")
    if not cc or not cxx:
        print("SKIP: gcc/g++ missing")
        return 77
    proto_dir = comp_bin.parent.parent / "protocols"
    if not (proto_dir / "xdg-shell-client-protocol.h").exists():
        print("SKIP: generated protocol headers missing")
        return 77

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        os.chmod(tmp, 0o700)
        for sub in ("home", "cfg", "data", "data/applications", "state"):
            (tmp / sub).mkdir(parents=True, exist_ok=True)

        # Write test .desktop file with StartupWMClass for exact matching test
        (tmp / "data/applications/demo-browser.desktop").write_text(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Demo Browser\n"
            "Exec=/usr/bin/true\n"
            "StartupWMClass=DemoBrowserWM\n"
            "Terminal=false\n",
            encoding="utf-8",
        )
        (tmp / "data/applications/tinexus-settings.desktop").write_text(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Settings\n"
            "Exec=/usr/bin/tinexus-settings-ui\n"
            "Terminal=false\n",
            encoding="utf-8",
        )
        (tmp / "data/applications/single-main-demo.desktop").write_text(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Single Main Demo\n"
            "Exec=/usr/bin/true\n"
            "StartupWMClass=SingleMainDemoWM\n"
            "SingleMainWindow=true\n"
            "Terminal=false\n",
            encoding="utf-8",
        )
        (tmp / "data/applications/google-chrome.desktop").write_text(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Chrome Like\n"
            "Exec=/usr/bin/true\n"
            "Terminal=false\n",
            encoding="utf-8",
        )

        # Compile small C++ probe against the real shared RestoreClient.hpp helper.
        probe_src = tmp / "policy_probe.cpp"
        probe_src.write_text(
            "#include <common/RestoreClient.hpp>\n"
            "int main(int argc, char** argv) {\n"
            "  if (argc < 3) return 2;\n"
            "  return tinexus::common::try_restore_single_instance_on_launch(argv[1], argv[2]) ? 0 : 1;\n"
            "}\n",
            encoding="utf-8",
        )
        probe_bin = tmp / "policy_probe"
        subprocess.run(
            [cxx, "-std=c++20", "-O2", f"-I{REPO_ROOT / 'src/common/include'}",
             str(probe_src), "-o", str(probe_bin)],
            check=True,
        )

        cfile = tmp / "client.c"
        cfile.write_text(CLIENT_SRC, encoding="utf-8")
        client_bin = tmp / "client"
        wl_flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "wayland-client"], text=True).split()
        subprocess.run(
            [
                cc, "-O2", str(cfile),
                str(proto_dir / "xdg-shell-protocol.c"),
                str(proto_dir / "wlr-foreign-toplevel-management-unstable-v1-protocol.c"),
                f"-I{proto_dir}",
                *wl_flags,
                "-o", str(client_bin),
            ],
            check=True,
        )

        base_env = {
            "PATH": "/usr/bin:/bin",
            "HOME": str(tmp / "home"),
            "XDG_CONFIG_HOME": str(tmp / "cfg"),
            "XDG_DATA_HOME": str(tmp / "data"),
            "XDG_DATA_DIRS": str(tmp / "data"),
            "XDG_STATE_HOME": str(tmp / "state"),
            "XDG_RUNTIME_DIR": str(tmp),
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_LIBINPUT_NO_DEVICES": "1",
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tmp / 'no-such-system-bus'}",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp / 'no-such-session-bus'}",
        }
        comp_log = tmp / "comp.log"
        fifo_path = tmp / "tinexus/comp-cmd.fifo"
        ctl_sock = tmp / "tinexus/comp-ctl.sock"

        with comp_log.open("w", encoding="utf-8") as lf:
            comp = subprocess.Popen([str(comp_bin)], env=base_env, stdout=lf, stderr=subprocess.STDOUT)
            try:
                sock = tmp / "wayland-0"
                for _ in range(80):
                    if sock.exists() and fifo_path.exists() and ctl_sock.exists():
                        break
                    time.sleep(0.05)
                assert sock.exists() and ctl_sock.exists(), f"tinexus-comp startup failed:\n{comp_log.read_text()}"

                client_env = {**base_env, "WAYLAND_DISPLAY": "wayland-0"}
                res = subprocess.run(
                    [str(client_bin), str(fifo_path), str(ctl_sock), "core"],
                    env=client_env,
                    capture_output=True,
                    text=True,
                    timeout=30,
                )
                print(res.stdout, end="")
                if res.returncode != 0:
                    print(res.stderr, file=sys.stderr)
                    print("--- COMP LOG ---", file=sys.stderr)
                    print(comp_log.read_text(encoding="utf-8")[-3000:], file=sys.stderr)
                    return res.returncode

                pres = subprocess.run(
                    [str(client_bin), str(fifo_path), str(ctl_sock), "policy", str(probe_bin)],
                    env=client_env,
                    capture_output=True,
                    text=True,
                    timeout=30,
                )
                print(pres.stdout, end="")
                if pres.returncode != 0:
                    print(pres.stderr, file=sys.stderr)
                    print("--- COMP LOG ---", file=sys.stderr)
                    print(comp_log.read_text(encoding="utf-8")[-3000:], file=sys.stderr)
                    return pres.returncode

                app_env = {**client_env, "QT_QPA_PLATFORM": "wayland"}
                for mode, binary in (("settings", settings_bin), ("about", about_bin), ("monitor", monitor_bin)):
                    if not binary.exists():
                        print(f"SKIP: {binary} not found for {mode} relaunch test")
                        continue
                    ares = subprocess.run(
                        [str(client_bin), str(fifo_path), str(ctl_sock), mode, str(binary)],
                        env=app_env,
                        capture_output=True,
                        text=True,
                        timeout=30,
                    )
                    print(ares.stdout, end="")
                    if ares.returncode != 0:
                        print(ares.stderr, file=sys.stderr)
                        print("--- COMP LOG ---", file=sys.stderr)
                        print(comp_log.read_text(encoding="utf-8")[-2000:], file=sys.stderr)
                        return ares.returncode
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
