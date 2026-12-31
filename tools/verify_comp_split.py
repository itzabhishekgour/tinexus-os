#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify that mechanical splits of src/comp/backend/wlroots_backend.cpp preserve
every function body identically compared to baseline commit 7f12df0.

Allowed difference:
  The single KI-090 line added in WlrootsBackend::shutdown() by commit da69523:
      safe_remove_listener(ls->scene_tree_destroy);

Fails (exit 1) on any missing, extra, duplicate, or modified function body.
"""

from __future__ import annotations

import argparse
import difflib
import re
import subprocess
import sys
from pathlib import Path

BASE_COMMIT = "7f12df0"
BASE_FILE = "src/comp/backend/wlroots_backend.cpp"
KI090_ALLOWED_LINE = "safe_remove_listener(ls->scene_tree_destroy);"


def tokenize_braces(text: str) -> list[tuple[str, int, int]]:
    """Return list of ('{'|'}', char_index, depth_at_token) skipping comments,
    string/char literals, raw strings, and preprocessor directive lines."""
    toks: list[tuple[str, int, int]] = []
    i = 0
    n = len(text)
    depth = 0
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            j = text.find("\n", i)
            i = n if j == -1 else j + 1
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            i = n if j == -1 else j + 2
            continue
        if c == "#" and (i == 0 or text[i - 1] == "\n"):
            while i < n:
                j = text.find("\n", i)
                if j == -1:
                    i = n
                    break
                if j > i and text[j - 1] == "\\":
                    i = j + 1
                    continue
                i = j + 1
                break
            continue
        if c == "R" and i + 1 < n and text[i + 1] == '"':
            p = text.find("(", i + 2)
            if p != -1:
                delim = text[i + 2 : p]
                end = ")" + delim + '"'
                j = text.find(end, p + 1)
                if j != -1:
                    i = j + len(end)
                    continue
        if c in ('"', "'"):
            q = c
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == q:
                    i += 1
                    break
                i += 1
            continue
        if c == "{":
            toks.append(("{", i, depth))
            depth += 1
        elif c == "}":
            depth -= 1
            toks.append(("}", i, depth))
        i += 1
    return toks


def strip_comments(text: str) -> str:
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            j = text.find("\n", i)
            if j == -1:
                break
            out.append("\n")
            i = j + 1
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            if j == -1:
                break
            out.append(" ")
            i = j + 2
            continue
        if c in ('"', "'"):
            q = c
            start = i
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == q:
                    i += 1
                    break
                i += 1
            out.append(text[start:i])
            continue
        out.append(c)
        i += 1
    return "".join(out)


def find_matching_paren_backward(s: str, close_idx: int) -> int:
    depth = 0
    i = close_idx
    while i >= 0:
        if s[i] == ")":
            depth += 1
        elif s[i] == "(":
            depth -= 1
            if depth == 0:
                return i
        i -= 1
    return -1


def strip_default_args(params: str) -> str:
    """Remove top-level '= <default>' initializers from a C++ parameter list."""
    parts: list[str] = []
    cur: list[str] = []
    angle = paren = brace = 0
    in_eq = False
    for ch in params:
        if ch == "<":
            angle += 1
        elif ch == ">" and angle > 0:
            angle -= 1
        elif ch == "(":
            paren += 1
        elif ch == ")" and paren > 0:
            paren -= 1
        elif ch == "{":
            brace += 1
        elif ch == "}" and brace > 0:
            brace -= 1
        if angle == 0 and paren == 0 and brace == 0:
            if ch == ",":
                parts.append("".join(cur).strip())
                cur = []
                in_eq = False
                continue
            if ch == "=":
                in_eq = True
                continue
        if not in_eq:
            cur.append(ch)
    if cur:
        parts.append("".join(cur).strip())
    norm_parts = []
    for p in parts:
        p = " ".join(p.split())
        if p:
            norm_parts.append(p)
    return "(" + ", ".join(norm_parts) + ")"


def strip_preprocessor_lines(text: str) -> str:
    return "\n".join(
        ln for ln in text.splitlines() if not ln.lstrip().startswith("#")
    )


def clean_header_tail(header: str) -> str:
    h = strip_preprocessor_lines(strip_comments(header)).strip()
    if not h:
        return ""
    cut = -1
    for sep in (";", "}", "{"):
        idx = h.rfind(sep)
        if idx > cut:
            cut = idx
    for acc in ("public:", "private:", "protected:"):
        idx = h.rfind(acc)
        if idx != -1 and idx + len(acc) - 1 > cut:
            cut = idx + len(acc) - 1
    return " ".join(h[cut + 1 :].split())


def parse_func_signature(header: str) -> tuple[str, str] | None:
    """Return (canonical_name, normalized_params) for a function header before '{',
    or None if the header is a struct/class/enum/namespace/initializer."""
    h = clean_header_tail(header)
    if not h:
        return None
    if re.match(r"^(namespace|struct|class|enum|union)\b", h) and "(" not in h:
        return None
    # Strip trailing qualifiers/initializer list: find parameter list closing ')'
    # Careful with constructors having ': m_member(val)'!
    # Scan top-level from left for the first '(' belonging to the function name.
    name_and_rest = h
    # Remove leading template<...>
    if name_and_rest.startswith("template"):
        t_start = name_and_rest.find("<")
        if t_start != -1:
            depth = 0
            for idx in range(t_start, len(name_and_rest)):
                if name_and_rest[idx] == "<":
                    depth += 1
                elif name_and_rest[idx] == ">":
                    depth -= 1
                    if depth == 0:
                        name_and_rest = name_and_rest[idx + 1 :].strip()
                        break
    # Skip assignment initializers like 'auto fn = []() {...}' or 'int x = foo()'.
    # Check for top-level '=' before the first '('.
    first_paren = name_and_rest.find("(")
    if first_paren == -1:
        return None
    before_paren = name_and_rest[:first_paren]
    if "=" in before_paren:
        return None
    # Match matching ')' for this first '('.
    depth = 0
    close_paren = -1
    for idx in range(first_paren, len(name_and_rest)):
        if name_and_rest[idx] == "(":
            depth += 1
        elif name_and_rest[idx] == ")":
            depth -= 1
            if depth == 0:
                close_paren = idx
                break
    if close_paren == -1:
        return None
    params_raw = name_and_rest[first_paren + 1 : close_paren]
    # Function name is the last token before first_paren.
    m = re.search(r"(~?[A-Za-z_]\w*(?:::\~?[A-Za-z_]\w*)*)\s*$", before_paren)
    if not m:
        return None
    name = m.group(1)
    # Reject control keywords.
    if name in ("if", "for", "while", "switch", "catch", "sizeof", "alignas", "decltype"):
        return None
    # Normalize nested/class-qualified names.
    if name.startswith("WlrootsBackend::WlrootsBackend"):
        name = "WlrootsBackend"
    elif name.startswith("WlrootsBackend::"):
        name = name[len("WlrootsBackend::") :]
    return (name, strip_default_args(params_raw))


def normalize_body(body_text: str) -> list[str]:
    """Strip leading/trailing whitespace on each line and drop blank lines."""
    lines = []
    for ln in body_text.splitlines():
        s = ln.strip()
        if s:
            lines.append(s)
    return lines


def extract_functions_from_file(path_label: str, text: str) -> tuple[dict[tuple[str, str], list[str]], list[str]]:
    """Extract all function bodies from a compositor backend file.

    Returns (mapping[(name, norm_params)] -> normalized_body_lines, duplicates).
    """
    toks = tokenize_braces(text)
    funcs: dict[tuple[str, str], list[str]] = {}
    dups: list[str] = []

    def add_func(sig: tuple[str, str], open_pos: int, close_pos: int, kind: str) -> None:
        key = sig
        body = normalize_body(text[open_pos + 1 : close_pos])
        if key in funcs:
            dups.append(f"{path_label}: duplicate definition of {key[0]}{key[1]} ({kind})")
            return
        funcs[key] = body

    def slice_header(pos: int, window: int = 900) -> str:
        raw_start = max(0, pos - window)
        if raw_start > 0:
            nl = text.rfind("\n", 0, raw_start)
            start = 0 if nl == -1 else nl + 1
        else:
            start = 0
        return text[start:pos]

    # Track namespace/class brace blocks cleanly using a stack.
    stack: list[tuple[int, int, str]] = []
    for ch, pos, d in toks:
        if ch == "{":
            pre = slice_header(pos)
            tail = clean_header_tail(pre)
            kind = "other"
            if re.match(r"^namespace\b", tail):
                kind = "namespace"
            elif re.match(r"^class\s+WlrootsBackend\b", tail) and "(" not in tail:
                kind = "wlroots_class"
            elif re.match(r"^(struct|class|enum|union)\b", tail) and "(" not in tail:
                kind = "type"
            stack.append((pos, d, kind))
        elif ch == "}":
            if not stack:
                continue
            opos, od, kind = stack.pop()
            parent_kind = stack[-1][2] if stack else "file"
            # Only inspect direct children of file/namespace or class WlrootsBackend.
            if parent_kind in ("file", "namespace") and kind == "other":
                pre = slice_header(opos)
                sig = parse_func_signature(pre)
                if sig is not None:
                    add_func(sig, opos, pos, "free/out-of-line")
            elif parent_kind == "wlroots_class" and kind == "other":
                pre = slice_header(opos)
                sig = parse_func_signature(pre)
                if sig is not None:
                    add_func(sig, opos, pos, "inline-method")

    return funcs, dups


def apply_allowed_ki090_diff(base_funcs: dict[tuple[str, str], list[str]]) -> dict[tuple[str, str], list[str]]:
    """Apply the single allowed KI-090 line in shutdown() to the baseline."""
    adjusted = dict(base_funcs)
    target_key = None
    for k in adjusted:
        if k[0] == "shutdown" and k[1] == "()":
            target_key = k
            break
    if target_key is None:
        raise RuntimeError("Could not find shutdown() in baseline 7f12df0")
    lines = list(adjusted[target_key])
    # Insert safe_remove_listener(ls->scene_tree_destroy); right before ls->scene_tree = nullptr;
    # inside the m_lock_surfaces loop.
    inserted = False
    for idx in range(len(lines) - 1):
        if (
            lines[idx] == "ls->scene_tree = nullptr;"
            and "m_lock_surfaces" in " ".join(lines[idx : idx + 3])
        ):
            lines.insert(idx, KI090_ALLOWED_LINE)
            inserted = True
            break
    if not inserted:
        raise RuntimeError("Could not locate KI-090 insertion site in baseline shutdown()")
    adjusted[target_key] = lines
    return adjusted


def collect_current_files(repo: Path) -> list[Path]:
    backend_dir = repo / "src/comp/backend"
    files = sorted(backend_dir.glob("wlroots_*.cpp"))
    hdr = backend_dir / "wlroots_backend_internal.hpp"
    if hdr.is_file():
        files.append(hdr)
    return files


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default=BASE_COMMIT, help=f"Baseline git commit (default: {BASE_COMMIT})")
    parser.add_argument("--verbose", action="store_true", help="Print count breakdown")
    args = parser.parse_args()

    repo = Path(__file__).resolve().parent.parent
    base_src = subprocess.check_output(
        ["git", "show", f"{args.base}:{BASE_FILE}"], cwd=repo, text=True
    )
    base_funcs, base_dups = extract_functions_from_file(f"{args.base}:{BASE_FILE}", base_src)
    if base_dups:
        print("INTERNAL ERROR: duplicate functions in baseline:", file=sys.stderr)
        for d in base_dups:
            print(" ", d, file=sys.stderr)
        return 2
    expected_funcs = apply_allowed_ki090_diff(base_funcs)

    cur_files = collect_current_files(repo)
    if not cur_files:
        print("ERROR: no wlroots_*.cpp files found", file=sys.stderr)
        return 1

    cur_funcs: dict[tuple[str, str], list[str]] = {}
    cur_owners: dict[tuple[str, str], str] = {}
    errors: list[str] = []

    for f in cur_files:
        rel = str(f.relative_to(repo))
        funcs, dups = extract_functions_from_file(rel, f.read_text(encoding="utf-8"))
        for d in dups:
            errors.append(d)
        for key, body in funcs.items():
            if key in cur_funcs:
                errors.append(
                    f"duplicate definition of {key[0]}{key[1]} in {cur_owners[key]} and {rel}"
                )
            else:
                cur_funcs[key] = body
                cur_owners[key] = rel

    missing = sorted(set(expected_funcs.keys()) - set(cur_funcs.keys()))
    extra = sorted(set(cur_funcs.keys()) - set(expected_funcs.keys()))
    changed = []
    for key in sorted(set(expected_funcs.keys()) & set(cur_funcs.keys())):
        if expected_funcs[key] != cur_funcs[key]:
            changed.append(key)

    for key in missing:
        errors.append(f"MISSING function body: {key[0]}{key[1]}")
    for key in extra:
        errors.append(f"EXTRA function body: {key[0]}{key[1]} (in {cur_owners[key]})")
    for key in changed:
        diff = "\n".join(
            difflib.unified_diff(
                expected_funcs[key],
                cur_funcs[key],
                fromfile=f"{args.base}:{key[0]}",
                tofile=f"{cur_owners[key]}:{key[0]}",
                lineterm="",
                n=2,
            )
        )
        errors.append(f"CHANGED function body: {key[0]}{key[1]}\n{diff}")

    if errors:
        print(f"FAIL: verify_comp_split found {len(errors)} problem(s):", file=sys.stderr)
        for e in errors[:20]:
            print(e, file=sys.stderr)
        if len(errors) > 20:
            print(f"... ({len(errors) - 20} more)", file=sys.stderr)
        return 1

    print(
        f"PASS: verify_comp_split matched {len(cur_funcs)}/{len(expected_funcs)} "
        f"function bodies across {len(cur_files)} file(s) against {args.base} "
        f"(only allowed diff: KI-090 in shutdown())."
    )
    if args.verbose:
        for f in cur_files:
            print(f"  - {f.relative_to(repo)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
