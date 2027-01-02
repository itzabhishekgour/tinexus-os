#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Regression test (KI-103): pause TinexusOutput commits after DRM EACCES until reactivation."""

import os
import shutil
import subprocess
import sys
import tempfile
import time

SHIM_SRC = r"""
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>

static atomic_int g_seen = 0;
static atomic_int g_denied = 0;

bool wlr_scene_output_commit(void* scene_output, void* options) {
    static bool (*real_fn)(void*, void*) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "wlr_scene_output_commit");
    int n = atomic_fetch_add(&g_seen, 1) + 1;
    if (n >= 2) {
        atomic_fetch_add(&g_denied, 1);
        errno = EACCES;
        return false;
    }
    return real_fn(scene_output, options);
}

__attribute__((destructor))
static void report(void) {
    fprintf(stderr, "[EACCES_SHIM] total_commits=%d denied_commits=%d\n",
            atomic_load(&g_seen), atomic_load(&g_denied));
}
"""


def main() -> int:
    comp_bin = os.environ.get("TINEXUS_COMP_BIN", "")
    if not comp_bin or not os.path.exists(comp_bin):
        print(f"FAIL: TINEXUS_COMP_BIN missing: {comp_bin!r}", file=sys.stderr)
        return 1

    tmp = tempfile.mkdtemp(prefix="tnx-ki103-")
    try:
        shim_c = os.path.join(tmp, "eacces.c")
        shim_so = os.path.join(tmp, "libeacces.so")
        with open(shim_c, "w", encoding="utf-8") as f:
            f.write(SHIM_SRC)
        subprocess.run(
            ["gcc", "-shared", "-fPIC", "-O1", "-o", shim_so, shim_c, "-ldl"],
            check=True,
        )

        rt = os.path.join(tmp, "rt")
        home = os.path.join(tmp, "home")
        os.makedirs(rt, mode=0o700)
        os.makedirs(os.path.join(home, ".config", "tinexus"), exist_ok=True)
        env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": home,
            "LC_ALL": "C.UTF-8",
            "XDG_RUNTIME_DIR": rt,
            "XDG_CONFIG_HOME": os.path.join(home, ".config"),
            "XDG_DATA_HOME": os.path.join(home, ".local", "share"),
            "XDG_STATE_HOME": os.path.join(home, ".local", "state"),
            "XDG_CACHE_HOME": os.path.join(home, ".cache"),
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={os.path.join(rt, 'no-sess')}",
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={os.path.join(rt, 'no-sys')}",
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": os.environ.get("WLR_RENDERER", "pixman"),
            "WLR_HEADLESS_OUTPUTS": "1",
            "WLR_LIBINPUT_NO_DEVICES": "1",
            "TINEXUS_GREETER_MODE": "1",
            "LD_PRELOAD": shim_so,
            "ASAN_OPTIONS": "verify_asan_link_order=0:detect_leaks=0",
        }

        proc = subprocess.Popen(
            [comp_bin], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
        )
        time.sleep(0.8)
        proc.terminate()
        out, _ = proc.communicate(timeout=4)

        failed_logs = out.count("Failed to commit scene output")
        pause_logs = out.count("Pausing output commits")
        denied = 0
        for line in out.splitlines():
            if "[EACCES_SHIM]" in line:
                print(line)
                for part in line.split():
                    if part.startswith("denied_commits="):
                        denied = int(part.split("=", 1)[1])

        if proc.returncode != 0:
            print(f"FAIL: tinexus-comp exited {proc.returncode}", file=sys.stderr)
            return 1
        if denied != 1 or failed_logs != 0 or pause_logs != 1:
            print(
                f"FAIL: expected denied=1 failed_logs=0 pause_logs=1, "
                f"got denied={denied} failed_logs={failed_logs} pause_logs={pause_logs}",
                file=sys.stderr,
            )
            return 1

        print("PASS: KI-103 paused output commits on first EACCES with zero spam")
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
