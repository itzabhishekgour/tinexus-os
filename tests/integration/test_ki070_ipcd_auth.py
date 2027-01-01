#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-070: tinexus-ipcd enforces peer executable identity for shell/blur/inhibit ownership."""

import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

MAGIC = 0x544E5853
VERSION = 0x0100
SYS_SUBSCRIBE = 2
SHELL_BLUR_STATE = 0x0081
SHELL_BLUR_REGION = 0x0093
SHORTCUTS_INHIBIT = 0x0076

SENDER_C = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#pragma pack(push, 1)
struct Header {
    uint32_t magic;
    uint16_t version;
    uint16_t msg_type;
    uint16_t flags;
    uint32_t sequence_id;
    uint32_t payload_len;
    uint32_t checksum;
};
struct BlurRegion {
    char wl_namespace[64];
    uint32_t count;
};
#pragma pack(pop)

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    const char *sock_path = argv[1];
    const char *mode = argv[2];

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return 3;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, sock_path, sizeof(addr.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) return 4;

    struct Header h;
    memset(&h, 0, sizeof(h));
    h.magic = 0x544E5853u;
    h.version = 0x0100u;

    if (strcmp(mode, "blur_state") == 0) {
        float val = 1.0f;
        h.msg_type = 0x0081u;
        h.payload_len = sizeof(val);
        write(fd, &h, sizeof(h));
        write(fd, &val, sizeof(val));
    } else if (strcmp(mode, "blur_region") == 0) {
        struct BlurRegion p;
        memset(&p, 0, sizeof(p));
        strncpy(p.wl_namespace, (argc >= 4) ? argv[3] : "tinexus-shell", sizeof(p.wl_namespace) - 1);
        p.count = 0;
        h.msg_type = 0x0093u;
        h.payload_len = sizeof(p);
        write(fd, &h, sizeof(h));
        write(fd, &p, sizeof(p));
    } else if (strcmp(mode, "inhibit") == 0) {
        uint8_t inh = 1;
        h.msg_type = 0x0076u;
        h.payload_len = sizeof(inh);
        write(fd, &h, sizeof(h));
        write(fd, &inh, sizeof(inh));
    } else {
        close(fd);
        return 5;
    }
    usleep(80000);
    close(fd);
    return 0;
}
"""


def send_frame(sock: socket.socket, msg_type: int, payload: bytes = b"") -> None:
    hdr = struct.pack("<IHHHIII", MAGIC, VERSION, msg_type, 0, 1, len(payload), 0)
    sock.sendall(hdr + payload)


def recv_msg_type(sock: socket.socket, timeout: float = 0.35) -> int | None:
    sock.settimeout(timeout)
    try:
        data = sock.recv(22)
        if len(data) < 22:
            return None
        _, _, msg_type, _, _, plen, _ = struct.unpack("<IHHHIII", data)
        if plen > 0:
            rem = plen
            while rem > 0:
                chunk = sock.recv(rem)
                if not chunk:
                    break
                rem -= len(chunk)
        return msg_type
    except socket.timeout:
        return None


def main() -> int:
    ipcd_bin = Path(sys.argv[1]) if len(sys.argv) >= 2 else Path(os.environ.get("TINEXUS_IPCD_BIN", ""))
    if not ipcd_bin.exists():
        print(f"SKIP: ipcd binary not found: {ipcd_bin}")
        return 77
    if not shutil.which("gcc"):
        print("SKIP: gcc missing")
        return 77

    tmp = Path(tempfile.mkdtemp(prefix="tinexus-ki070-"))
    ipcd = None
    try:
        (tmp / "bin").mkdir(mode=0o700)
        (tmp / "rt" / "tinexus").mkdir(parents=True, mode=0o700)
        iso_ipcd = tmp / "bin" / ipcd_bin.name
        shutil.copy2(ipcd_bin, iso_ipcd)

        sender_c = tmp / "sender.c"
        untrusted = tmp / "untrusted_sender"
        sender_c.write_text(SENDER_C, encoding="utf-8")
        subprocess.run(["gcc", "-O2", str(sender_c), "-o", str(untrusted)], check=True)

        shell_sender = tmp / "bin" / "tinexus-shell"
        dock_sender = tmp / "bin" / "tinexus-dock"
        settings_sender = tmp / "bin" / "tinexus-settings-ui"
        shutil.copy2(untrusted, shell_sender)
        shutil.copy2(untrusted, dock_sender)
        shutil.copy2(untrusted, settings_sender)

        sock_path = tmp / "rt" / "tinexus" / "ipc.sock"
        env = dict(os.environ, XDG_RUNTIME_DIR=str(tmp / "rt"), TINEXUS_LOG_LEVEL="warn")
        ipcd = subprocess.Popen([str(iso_ipcd)], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

        deadline = time.monotonic() + 5.0
        while time.monotonic() < deadline and not sock_path.exists():
            time.sleep(0.05)
        assert sock_path.exists(), "ipc.sock did not appear"

        sub = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sub.connect(str(sock_path))
        for topic in (SHELL_BLUR_STATE, SHELL_BLUR_REGION, SHORTCUTS_INHIBIT):
            send_frame(sub, SYS_SUBSCRIBE, struct.pack("<H", topic))
        time.sleep(0.08)

        # 1. Untrusted client must be rejected for all three privileged message classes
        for mode in ("blur_state", "blur_region", "inhibit"):
            subprocess.run([str(untrusted), str(sock_path), mode], check=True)
            got = recv_msg_type(sub, 0.25)
            if got is not None:
                print(f"FAIL: untrusted client spoofed msg_type=0x{got:04x} (mode={mode})", file=sys.stderr)
                sub.close()
                return 1

        # 2. Trusted first-party senders must succeed for their respective messages
        subprocess.run([str(shell_sender), str(sock_path), "blur_state"], check=True)
        assert recv_msg_type(sub, 0.5) == SHELL_BLUR_STATE, "tinexus-shell SHELL_BLUR_STATE rejected"

        subprocess.run([str(dock_sender), str(sock_path), "blur_region", "tinexus-dock"], check=True)
        assert recv_msg_type(sub, 0.5) == SHELL_BLUR_REGION, "tinexus-dock SHELL_BLUR_REGION rejected"

        subprocess.run([str(settings_sender), str(sock_path), "inhibit"], check=True)
        assert recv_msg_type(sub, 0.5) == SHORTCUTS_INHIBIT, "tinexus-settings-ui SHORTCUTS_INHIBIT rejected"

        # 3. Cross-role spoofing (e.g. tinexus-dock trying SHELL_BLUR_STATE) must be rejected
        subprocess.run([str(dock_sender), str(sock_path), "blur_state"], check=True)
        assert recv_msg_type(sub, 0.25) is None, "tinexus-dock unexpectedly allowed to send SHELL_BLUR_STATE"

        sub.close()
        print("PASS: test_ki070_ipcd_auth")
        return 0
    finally:
        if ipcd is not None and ipcd.poll() is None:
            ipcd.terminate()
            try:
                ipcd.wait(timeout=4)
            except subprocess.TimeoutExpired:
                ipcd.kill()
                ipcd.wait(timeout=2)
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
