#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify tinexus-serviced signal handler performs no unsafe work."""

from pathlib import Path
import re
import sys


def extract_signal_handler(src: str) -> str:
    match = re.search(r"\bvoid\s+signal_handler\s*\([^)]*\)\s*\{", src)
    if not match:
        raise AssertionError("signal_handler() not found in src/serviced/main.cpp")
    start = match.end()
    depth = 1
    i = start
    while i < len(src) and depth > 0:
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
        i += 1
    if depth != 0:
        raise AssertionError("Unbalanced braces in signal_handler()")
    return src[match.start() : i]


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    main_cpp = (repo / "src" / "serviced" / "main.cpp").read_text(encoding="utf-8")
    body = extract_signal_handler(main_cpp)

    forbidden = [
        "waitpid",
        "handle_child_exit",
        "set_shutting_down",
        "->stop(",
        ".stop(",
        "log::",
        "malloc",
        "new ",
    ]
    errors = []
    for token in forbidden:
        if token in body:
            errors.append(f"forbidden call '{token}' inside signal_handler()")

    if "pipe2(" not in main_cpp:
        errors.append("missing pipe2() self-pipe setup in src/serviced/main.cpp")
    if "sigaction(" not in main_cpp:
        errors.append("missing sigaction() registration in src/serviced/main.cpp")
    if "set_signal_fd(" not in main_cpp:
        errors.append("missing set_signal_fd() registration in src/serviced/main.cpp")
    if "SA_NOCLDSTOP" not in main_cpp:
        errors.append("missing SA_NOCLDSTOP flag for SIGCHLD")

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1

    print("PASS: test_serviced_sigchld")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
