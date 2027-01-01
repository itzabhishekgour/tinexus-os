#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Isolated headless integration test: saved disabled output profile.
  1. Starts a private dbus-daemon with a mock org.freedesktop.Notifications server.
  2. Seeds displays.toml with two outputs where the second output is enabled=false
     under projection_mode=2 (Single).
  3. Starts headless tinexus-comp with WLR_HEADLESS_OUTPUTS=2.
  4. Verifies:
     - The disabled output is NOT enabled first and then turned off.
     - Telemetry outputs file is written atomically (sidecar outputs.lock exists)
       and reports HEADLESS-1 enabled=1, HEADLESS-2 enabled=0, projection|2.
     - A plain org.freedesktop.Notifications.Notify call is received with exact body:
       "External display connected but turned off by your saved layout. Open Settings > Display."
       and zero action buttons (actions array length == 0).
"""

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

MOCK_NOTIF_SRC = r"""
#include <systemd/sd-bus.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *g_log_path = NULL;
static volatile int g_done = 0;

static int method_notify(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)userdata;
    (void)ret_error;
    const char *app_name = NULL, *app_icon = NULL, *summary = NULL, *body = NULL;
    uint32_t replaces_id = 0;
    int32_t expire_timeout = -1;
    int r = sd_bus_message_read(m, "susss", &app_name, &replaces_id, &app_icon, &summary, &body);
    if (r < 0) return r;

    int action_count = 0;
    r = sd_bus_message_enter_container(m, 'a', "s");
    if (r < 0) return r;
    const char *act = NULL;
    while ((r = sd_bus_message_read(m, "s", &act)) > 0) {
        action_count++;
    }
    if (r < 0) return r;
    sd_bus_message_exit_container(m);

    r = sd_bus_message_skip(m, "a{sv}");
    if (r < 0) return r;
    r = sd_bus_message_read(m, "i", &expire_timeout);
    if (r < 0) return r;

    if (g_log_path) {
        FILE *f = fopen(g_log_path, "a");
        if (f) {
            fprintf(f, "ACTIONS=%d\nSUMMARY=%s\nBODY=%s\n", action_count,
                    summary ? summary : "", body ? body : "");
            fclose(f);
        }
    }
    g_done = 1;
    return sd_bus_reply_method_return(m, "u", (uint32_t)1);
}

static const sd_bus_vtable notif_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", method_notify, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    g_log_path = argv[1];
    sd_bus *bus = NULL;
    int r = sd_bus_open_user(&bus);
    if (r < 0) { fprintf(stderr, "sd_bus_open_user failed: %d\n", r); return 3; }
    r = sd_bus_add_object_vtable(bus, NULL, "/org/freedesktop/Notifications",
                                 "org.freedesktop.Notifications", notif_vtable, NULL);
    if (r < 0) { fprintf(stderr, "vtable failed: %d\n", r); return 4; }
    r = sd_bus_request_name(bus, "org.freedesktop.Notifications", 0);
    if (r < 0) { fprintf(stderr, "request_name failed: %d\n", r); return 5; }
    FILE *rf = fopen(argc >= 3 ? argv[2] : "/dev/null", "w");
    if (rf) { fprintf(rf, "ready\n"); fclose(rf); }

    for (int i = 0; i < 150 && !g_done; ++i) {
        r = sd_bus_process(bus, NULL);
        if (r < 0) break;
        if (r == 0) sd_bus_wait(bus, 100000);
    }
    sd_bus_unref(bus);
    return 0;
}
"""

EXPECTED_BODY = (
    "External display connected but turned off by your saved layout. "
    "Open Settings > Display."
)


def main() -> int:
    comp_bin = os.environ.get("TINEXUS_COMP_BIN")
    if not comp_bin or not os.path.isfile(comp_bin):
        print("SKIP: TINEXUS_COMP_BIN not found", file=sys.stderr)
        return 77
    if not shutil.which("dbus-daemon") or not shutil.which("gcc"):
        print("SKIP: dbus-daemon or gcc not available", file=sys.stderr)
        return 77

    with tempfile.TemporaryDirectory(prefix="tx-saved-off-") as tmp:
        tmp_path = Path(tmp)
        home_dir = tmp_path / "home"
        cfg_dir = home_dir / ".config" / "tinexus"
        run_dir = tmp_path / "run"
        cfg_dir.mkdir(parents=True)
        run_dir.mkdir(parents=True)

        # Compile tiny mock org.freedesktop.Notifications server
        src_file = tmp_path / "mock_notif.c"
        mock_bin = tmp_path / "mock_notif"
        src_file.write_text(MOCK_NOTIF_SRC)
        cflags = subprocess.check_output(["pkg-config", "--cflags", "libsystemd"], text=True).split()
        libs = subprocess.check_output(["pkg-config", "--libs", "libsystemd"], text=True).split()
        subprocess.check_call(["gcc", "-O2", "-o", str(mock_bin), str(src_file), *cflags, *libs])

        # Start private session bus
        dbus_proc = subprocess.Popen(
            ["dbus-daemon", "--session", "--nofork", "--print-address=1"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        comp_proc = None
        mock_proc = None
        try:
            bus_addr = dbus_proc.stdout.readline().strip()
            if not bus_addr:
                print("FAIL: dbus-daemon did not print address", file=sys.stderr)
                return 1

            notif_log = tmp_path / "notif.log"
            notif_ready = tmp_path / "notif.ready"
            base_env = {
                "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
                "HOME": str(home_dir),
                "XDG_CONFIG_HOME": str(home_dir / ".config"),
                "XDG_RUNTIME_DIR": str(run_dir),
                "DBUS_SESSION_BUS_ADDRESS": bus_addr,
                "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent/tinexus-test-sysbus",
            }
            mock_proc = subprocess.Popen([str(mock_bin), str(notif_log), str(notif_ready)], env=base_env)
            for _ in range(50):
                if notif_ready.exists():
                    break
                time.sleep(0.05)
            if not notif_ready.exists():
                print("FAIL: mock notification server failed to start", file=sys.stderr)
                return 1

            # Probe arrival order so the test never hardcodes wlroots' internal output order.
            # Keep the first-arriving output enabled/primary and disable the second-arriving one.
            probe_env = dict(base_env)
            probe_env["WLR_BACKENDS"] = "headless"
            probe_env["WLR_RENDERER"] = "pixman"
            probe_env["WLR_HEADLESS_OUTPUTS"] = "2"
            probe_env["TINEXUS_NO_XWAYLAND"] = "1"
            outputs_file = run_dir / "tinexus" / "outputs"
            probe_proc = subprocess.Popen(
                [comp_bin], env=probe_env,
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            )
            order = []
            p_deadline = time.monotonic() + 5.0
            while time.monotonic() < p_deadline:
                if outputs_file.exists():
                    lines = [l for l in outputs_file.read_text().splitlines() if l.startswith("output|")]
                    if len(lines) >= 2:
                        order = [l.split("|")[1] for l in lines[:2]]
                        break
                time.sleep(0.05)
            probe_proc.send_signal(signal.SIGTERM)
            try:
                probe_proc.wait(timeout=4)
            except subprocess.TimeoutExpired:
                probe_proc.kill()
                probe_proc.wait()
            if len(order) != 2:
                print(f"FAIL: could not probe 2 headless outputs (got {order})", file=sys.stderr)
                return 1
            first_out, second_out = order[0], order[1]
            if outputs_file.exists():
                outputs_file.unlink()
            profile_key = "|".join(sorted([f"conn:{first_out}", f"conn:{second_out}"]))

            # Seed displays.toml where first_out is enabled/primary and second_out is disabled.
            displays_toml = cfg_dir / "displays.toml"
            displays_toml.write_text(
                f'version = 1\n\n'
                f'[[profile]]\n'
                f'key = "{profile_key}"\n'
                f'projection_mode = 2\n\n'
                f'[[profile.output]]\n'
                f'id = "conn:{first_out}"\n'
                f'connector = "{first_out}"\n'
                f'enabled = true\n'
                f'primary = true\n'
                f'x = 0\n'
                f'y = 0\n'
                f'width = 1280\n'
                f'height = 720\n'
                f'refresh_mhz = 60000\n'
                f'scale = 1\n'
                f'transform = 0\n'
                f'vrr = false\n'
                f'mirror_of = ""\n\n'
                f'[[profile.output]]\n'
                f'id = "conn:{second_out}"\n'
                f'connector = "{second_out}"\n'
                f'enabled = false\n'
                f'primary = false\n'
                f'x = 1280\n'
                f'y = 0\n'
                f'width = 1024\n'
                f'height = 768\n'
                f'refresh_mhz = 60000\n'
                f'scale = 1\n'
                f'transform = 0\n'
                f'vrr = false\n'
                f'mirror_of = ""\n'
            )

            comp_env = dict(probe_env)
            comp_log_path = tmp_path / "comp.log"
            with open(comp_log_path, "w") as comp_log:
                comp_proc = subprocess.Popen(
                    [comp_bin],
                    env=comp_env,
                    stdout=comp_log,
                    stderr=subprocess.STDOUT,
                )
                deadline = time.monotonic() + 8.0
                while time.monotonic() < deadline:
                    if comp_proc.poll() is not None:
                        break
                    if outputs_file.exists():
                        txt = outputs_file.read_text()
                        if first_out in txt and second_out in txt and notif_log.exists():
                            break
                    time.sleep(0.1)

                # Give async notification thread a brief window if outputs just landed
                notif_deadline = time.monotonic() + 2.0
                while time.monotonic() < notif_deadline and not notif_log.exists():
                    time.sleep(0.05)

                comp_proc.send_signal(signal.SIGTERM)
                try:
                    comp_rc = comp_proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    comp_proc.kill()
                    comp_rc = comp_proc.wait()
                assert comp_rc == 0, f"tinexus-comp exited with {comp_rc}"

            comp_text = comp_log_path.read_text(errors="replace")
            if not outputs_file.exists():
                print("FAIL: outputs telemetry file missing\n" + comp_text[-2000:], file=sys.stderr)
                return 1
            out_text = outputs_file.read_text()
            lock_file = run_dir / "tinexus" / "outputs.lock"
            if not lock_file.exists():
                print("FAIL: expected atomic outputs.lock sidecar file", file=sys.stderr)
                return 1
            if "projection|2" not in out_text:
                print(f"FAIL: expected projection|2 in outputs:\n{out_text}", file=sys.stderr)
                return 1

            sec_lines = [l for l in out_text.splitlines() if l.startswith(f"output|{second_out}|")]
            if not sec_lines:
                print(f"FAIL: {second_out} missing from outputs:\n{out_text}", file=sys.stderr)
                return 1
            cols = sec_lines[0].split("|")
            if len(cols) < 10 or cols[9] != "0":
                print(f"FAIL: expected {second_out} enabled=0 in outputs, got: {sec_lines[0]}", file=sys.stderr)
                return 1
            if cols[2] != "1024x768" or cols[3] != "60000":
                print(f"FAIL: expected disabled {second_out} telemetry to report 1024x768|60000 (saved/preferred fallback), got: {cols[2]}|{cols[3]} ({sec_lines[0]})", file=sys.stderr)
                return 1

            # Crucial invariant: second_out must NEVER be enabled first and then disabled!
            if f"Output '{second_out}' successfully enabled." in comp_text:
                print(f"FAIL: {second_out} was enabled first and then disabled instead of staying disabled", file=sys.stderr)
                return 1
            if f"Keeping output '{second_out}' disabled per saved display profile" not in comp_text:
                print(f"FAIL: missing expected log line keeping {second_out} disabled\n" + comp_text[-2000:], file=sys.stderr)
                return 1

            if not notif_log.exists():
                print("FAIL: expected plain org.freedesktop.Notifications.Notify call was not received\n" + comp_text[-2000:], file=sys.stderr)
                return 1
            ntxt = notif_log.read_text()
            if "ACTIONS=0" not in ntxt:
                print(f"FAIL: notification must have zero action buttons, got:\n{ntxt}", file=sys.stderr)
                return 1
            if f"BODY={EXPECTED_BODY}" not in ntxt:
                print(f"FAIL: unexpected notification body, got:\n{ntxt}", file=sys.stderr)
                return 1

            print("PASS: integration_test_comp_saved_disabled_output")
            return 0
        finally:
            for p in (comp_proc, mock_proc, dbus_proc):
                if p and p.poll() is None:
                    p.terminate()
                    try:
                        p.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        p.wait()


if __name__ == "__main__":
    raise SystemExit(main())
