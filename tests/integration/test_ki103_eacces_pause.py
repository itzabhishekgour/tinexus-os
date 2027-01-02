#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Regression test (KI-103): bounded retry & pause on DRM EACCES without permanent freeze.

Covers two scenarios (never touching real displays, HOME, or XDG_RUNTIME_DIR):
1. Persistent EACCES: commits back off with bounded retries (no flood, 1 pause log, 0 error spam).
2. Single transient EACCES with session never toggling active: auto-recovers via bounded retry
   timer instead of staying frozen permanently.
"""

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
#include <stdlib.h>
#include <string.h>

static atomic_int g_seen = 0;
static atomic_int g_denied = 0;
static atomic_int g_after_ok = 0;

bool wlr_scene_output_commit(void* scene_output, void* options) {
    static bool (*real_fn)(void*, void*) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "wlr_scene_output_commit");
    const char* mode = getenv("EACCES_MODE");
    const bool transient = (mode && strcmp(mode, "transient") == 0);
    int n = atomic_fetch_add(&g_seen, 1) + 1;
    if (transient ? (n == 2) : (n >= 2)) {
        atomic_fetch_add(&g_denied, 1);
        errno = EACCES;
        return false;
    }
    bool ok = real_fn(scene_output, options);
    if (n >= 3 && ok) {
        atomic_fetch_add(&g_after_ok, 1);
    }
    return ok;
}

__attribute__((destructor))
static void report(void) {
    fprintf(stderr, "[EACCES_SHIM] total_commits=%d denied_commits=%d recovered_ok=%d\n",
            atomic_load(&g_seen), atomic_load(&g_denied), atomic_load(&g_after_ok));
}
"""


def run_case(tmp: str, shim_so: str, comp_bin: str, mode: str, duration_s: float) -> tuple[int, str, dict[str, int]]:
    rt = os.path.join(tmp, f"rt-{mode}")
    home = os.path.join(tmp, f"home-{mode}")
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
        "EACCES_MODE": mode,
        "ASAN_OPTIONS": "verify_asan_link_order=0:detect_leaks=0",
    }

    proc = subprocess.Popen(
        [comp_bin], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
    )
    time.sleep(duration_s)
    proc.terminate()
    out, _ = proc.communicate(timeout=4)

    stats: dict[str, int] = {"total_commits": 0, "denied_commits": 0, "recovered_ok": 0}
    for line in out.splitlines():
        if "[EACCES_SHIM]" in line:
            print(f"[{mode}] {line}")
            for part in line.split():
                if "=" in part:
                    k, v = part.split("=", 1)
                    if k in stats:
                        stats[k] = int(v)
    return proc.returncode, out, stats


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

        # Case 1: Persistent EACCES — bounded backoff (250ms, 500ms, ...), no flood, 0 error spam.
        rc1, out1, st1 = run_case(tmp, shim_so, comp_bin, "persistent", 0.9)
        err1 = out1.count("Failed to commit scene output")
        pause1 = out1.count("Pausing output commits")
        if rc1 != 0 or err1 != 0 or pause1 != 1 or st1["denied_commits"] < 1 or st1["denied_commits"] > 4:
            print(
                f"FAIL [persistent]: rc={rc1} err={err1} pause={pause1} stats={st1}",
                file=sys.stderr,
            )
            return 1
        print(f"PASS [persistent]: bounded backoff ({st1['denied_commits']} probes in 0.9s, 0 spam)")

        # Case 2: Single transient EACCES with session never toggling active — must auto-recover.
        rc2, out2, st2 = run_case(tmp, shim_so, comp_bin, "transient", 0.9)
        err2 = out2.count("Failed to commit scene output")
        pause2 = out2.count("Pausing output commits")
        rec2 = out2.count("Recovered output commits")
        if rc2 != 0 or err2 != 0 or pause2 != 1 or rec2 != 1 or st2["denied_commits"] != 1 or st2["recovered_ok"] < 1:
            print(
                f"FAIL [transient]: rc={rc2} err={err2} pause={pause2} recovered={rec2} stats={st2}",
                file=sys.stderr,
            )
            return 1
        print(f"PASS [transient]: auto-recovered after single EACCES (recovered_ok={st2['recovered_ok']})")

        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
