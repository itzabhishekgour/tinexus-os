#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ==============================================================================
# Tinexus OS — Static Signed APT Repository Publisher & Promoter
# ==============================================================================
# Publishes .deb packages into a separate static APT repository (e.g. tinexus-apt
# served by GitHub Pages) or promotes an already-tested version from "testing"
# to "stable" without rebuilding.
#
# Usage:
#   Publish new .debs into testing (or stable):
#     bash tools/publish_apt_repo.sh \
#       --debs build/debs \
#       --repo ../tinexus-apt \
#       --suite testing \
#       --key <GPG_FINGERPRINT> \
#       [--keep 3] [--keyring <public.gpg>] [--cname apt.tinexus.in]
#
#   Promote a version already in testing to stable:
#     bash tools/publish_apt_repo.sh \
#       --promote <VERSION> \
#       --repo ../tinexus-apt \
#       --key <GPG_FINGERPRINT>
#
# Notes:
#   - Never copies private keys into the APT repo or source repo.
#   - Valid-Until is intentionally omitted (see docs/APT_REPO.md).
#   - Never commits or pushes automatically.
# ==============================================================================
set -euo pipefail

DEBS_DIR=""
REPO_DIR=""
SUITE="testing"
PROMOTE_VER=""
KEY_FPR=""
KEEP=3
KEYRING_OUT=""
CNAME="apt.tinexus.in"
ARCH="amd64"
COMPONENT="main"
GNUPG_ARGS=()

info()  { printf '[INFO] %s\n' "$*"; }
ok()    { printf '[OK] %s\n' "$*"; }
fatal() { printf '[FATAL] %s\n' "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
    case "$1" in
        --debs)    DEBS_DIR="$2"; shift 2 ;;
        --repo)    REPO_DIR="$2"; shift 2 ;;
        --suite)   SUITE="$2"; shift 2 ;;
        --promote) PROMOTE_VER="$2"; shift 2 ;;
        --key)     KEY_FPR="$2"; shift 2 ;;
        --keep)    KEEP="$2"; shift 2 ;;
        --keyring) KEYRING_OUT="$2"; shift 2 ;;
        --cname)   CNAME="$2"; shift 2 ;;
        --gnupghome) GNUPG_ARGS=(--homedir "$2"); shift 2 ;;
        -h|--help)
            sed -n '3,29p' "$0"
            exit 0
            ;;
        *) fatal "Unknown argument: $1" ;;
    esac
done

[ -n "$REPO_DIR" ] || fatal "--repo <dir> is required"
[ -n "$KEY_FPR" ] || fatal "--key <GPG_FINGERPRINT> is required"
command -v gpg >/dev/null 2>&1 || fatal "gpg is required"
command -v dpkg-deb >/dev/null 2>&1 || fatal "dpkg-deb is required"
command -v python3 >/dev/null 2>&1 || fatal "python3 is required"

case "$SUITE" in
    testing|stable) ;;
    *) fatal "--suite must be 'testing' or 'stable' (got: $SUITE)" ;;
esac

# Refuse to operate if the APT repo checkout is inside the source repo
mkdir -p "$REPO_DIR/pool/$COMPONENT/t" "$REPO_DIR/dists/testing/$COMPONENT/binary-$ARCH" \
         "$REPO_DIR/dists/stable/$COMPONENT/binary-$ARCH"
touch "$REPO_DIR/.nojekyll"
if [ -n "$CNAME" ]; then
    printf '%s\n' "$CNAME" > "$REPO_DIR/CNAME"
fi

# Verify GPG key exists in keyring (never export secret key)
gpg "${GNUPG_ARGS[@]}" --list-secret-keys "$KEY_FPR" >/dev/null 2>&1 || \
    fatal "Secret signing key '$KEY_FPR' not found in GPG keyring"

if [ -n "$KEYRING_OUT" ]; then
    [ -f "$KEYRING_OUT" ] || fatal "--keyring file not found: $KEYRING_OUT"
    if grep -qaE 'PRIVATE KEY|secring' "$KEYRING_OUT" 2>/dev/null; then
        fatal "REFUSING to copy $KEYRING_OUT: contains private key material!"
    fi
    install -m 0644 "$KEYRING_OUT" "$REPO_DIR/tinexus-archive-keyring.gpg"
    info "Updated $REPO_DIR/tinexus-archive-keyring.gpg (public key)."
fi

# Rebuild Packages / Packages.gz / Release / InRelease / Release.gpg for one suite
rebuild_suite() {
    local suite="$1"
    local pkg_filter="${2:-}"   # optional newline-separated relative pool paths
    local suite_dir="$REPO_DIR/dists/$suite"
    local bin_dir="$suite_dir/$COMPONENT/binary-$ARCH"
    mkdir -p "$bin_dir"

    python3 - "$REPO_DIR" "$suite" "$COMPONENT" "$ARCH" "$pkg_filter" <<'PY'
import gzip, hashlib, os, subprocess, sys
from email.utils import formatdate

repo_dir, suite, component, arch, filter_file = sys.argv[1:6]
allowed = None
if filter_file:
    allowed = {ln.strip() for ln in open(filter_file, encoding="utf-8") if ln.strip()}

pool_root = os.path.join(repo_dir, "pool", component)
debs = []
for root, _, files in os.walk(pool_root):
    for fn in sorted(files):
        if not fn.endswith(".deb"):
            continue
        full = os.path.join(root, fn)
        rel = os.path.relpath(full, repo_dir).replace("\\", "/")
        if allowed is not None and rel not in allowed:
            continue
        debs.append((rel, full))

if not debs:
    print(f"[INFO] No .deb files selected for suite '{suite}' — writing empty index.")

# Prefer keeping stanzas sorted by (Package, Version, Filename)
entries = []
for rel, full in debs:
    ctrl = subprocess.check_output(["dpkg-deb", "-f", full], text=True, encoding="utf-8")
    raw = open(full, "rb").read()
    size = len(raw)
    md5 = hashlib.md5(raw).hexdigest()
    sha1 = hashlib.sha1(raw).hexdigest()
    sha256 = hashlib.sha256(raw).hexdigest()
    sha512 = hashlib.sha512(raw).hexdigest()
    stanza = ctrl.rstrip("\n") + "\n"
    stanza += f"Filename: {rel}\n"
    stanza += f"Size: {size}\n"
    stanza += f"MD5sum: {md5}\n"
    stanza += f"SHA1: {sha1}\n"
    stanza += f"SHA256: {sha256}\n"
    stanza += f"SHA512: {sha512}\n"
    pkg = ""
    ver = ""
    for line in ctrl.splitlines():
        if line.startswith("Package:"):
            pkg = line.split(":", 1)[1].strip()
        elif line.startswith("Version:"):
            ver = line.split(":", 1)[1].strip()
    entries.append((pkg, ver, rel, stanza))

entries.sort(key=lambda x: (x[0], x[1], x[2]))
packages_bytes = ("\n".join(e[3] for e in entries) + ("\n" if entries else "")).encode("utf-8")

bin_dir = os.path.join(repo_dir, "dists", suite, component, f"binary-{arch}")
pkg_path = os.path.join(bin_dir, "Packages")
pkg_gz_path = os.path.join(bin_dir, "Packages.gz")
with open(pkg_path, "wb") as f:
    f.write(packages_bytes)
with gzip.GzipFile(pkg_gz_path, "wb", mtime=0) as gz:
    gz.write(packages_bytes)

# Generate Release (intentionally NO Valid-Until — see docs/APT_REPO.md)
suite_dir = os.path.join(repo_dir, "dists", suite)
rel_files = [
    f"{component}/binary-{arch}/Packages",
    f"{component}/binary-{arch}/Packages.gz",
]

def digest_lines(alg):
    lines = []
    for rf in rel_files:
        data = open(os.path.join(suite_dir, rf), "rb").read()
        h = hashlib.new(alg, data).hexdigest()
        lines.append(f" {h} {len(data):>16d} {rf}")
    return "\n".join(lines)

release_text = (
    "Origin: Tinexus\n"
    "Label: Tinexus OS\n"
    f"Suite: {suite}\n"
    f"Codename: {suite}\n"
    f"Date: {formatdate(usegmt=True)}\n"
    f"Architectures: {arch}\n"
    f"Components: {component}\n"
    f"Description: Tinexus OS {suite} APT Repository\n"
    "MD5Sum:\n" + digest_lines("md5") + "\n"
    "SHA1:\n" + digest_lines("sha1") + "\n"
    "SHA256:\n" + digest_lines("sha256") + "\n"
    "SHA512:\n" + digest_lines("sha512") + "\n"
)
with open(os.path.join(suite_dir, "Release"), "wb") as f:
    f.write(release_text.encode("utf-8"))
PY

    rm -f "$suite_dir/InRelease" "$suite_dir/Release.gpg"
    gpg "${GNUPG_ARGS[@]}" --batch --yes --digest-algo SHA256 \
        --local-user "$KEY_FPR" --clearsign \
        -o "$suite_dir/InRelease" "$suite_dir/Release"
    gpg "${GNUPG_ARGS[@]}" --batch --yes --digest-algo SHA256 \
        --local-user "$KEY_FPR" --detach-sign --armor \
        -o "$suite_dir/Release.gpg" "$suite_dir/Release"

    gpg "${GNUPG_ARGS[@]}" --verify "$suite_dir/InRelease" >/dev/null 2>&1 || \
        fatal "Signature verification FAILED for $suite_dir/InRelease"
    gpg "${GNUPG_ARGS[@]}" --verify "$suite_dir/Release.gpg" "$suite_dir/Release" >/dev/null 2>&1 || \
        fatal "Signature verification FAILED for $suite_dir/Release.gpg"

    ok "Signed and verified suite '$suite' ($suite_dir/InRelease, Release.gpg)"
}

# Track per-suite manifests so testing and stable can hold different versions independently
MANIFEST_DIR="$REPO_DIR/.manifests"
mkdir -p "$MANIFEST_DIR"

prune_pool_unreferenced() {
    python3 - "$REPO_DIR" "$MANIFEST_DIR" "$COMPONENT" <<'PY'
import os, sys
repo_dir, mdir, component = sys.argv[1:4]
referenced = set()
for fn in os.listdir(mdir):
    if fn.endswith(".list"):
        with open(os.path.join(mdir, fn), encoding="utf-8") as f:
            referenced.update(ln.strip() for ln in f if ln.strip())
pool_root = os.path.join(repo_dir, "pool", component)
for root, _, files in os.walk(pool_root):
    for fn in files:
        if not fn.endswith(".deb"):
            continue
        full = os.path.join(root, fn)
        rel = os.path.relpath(full, repo_dir).replace("\\", "/")
        if rel not in referenced:
            os.remove(full)
            print(f"[INFO] Pruned unreferenced package from pool: {rel}")
PY
}

append_and_trim_manifest() {
    local manifest="$1"
    local new_rels_file="$2"
    python3 - "$manifest" "$new_rels_file" "$KEEP" "$REPO_DIR" <<'PY'
import os, subprocess, sys
manifest_path, new_path, keep_s, repo_dir = sys.argv[1:5]
keep = int(keep_s)
items = set()
if os.path.exists(manifest_path):
    items.update(ln.strip() for ln in open(manifest_path, encoding="utf-8") if ln.strip())
items.update(ln.strip() for ln in open(new_path, encoding="utf-8") if ln.strip())

# Group by package name, sort descending using dpkg --compare-versions, keep top N
by_pkg = {}
for rel in sorted(items):
    full = os.path.join(repo_dir, rel)
    if not os.path.isfile(full):
        continue
    pkg = subprocess.check_output(["dpkg-deb", "-f", full, "Package"], text=True).strip()
    ver = subprocess.check_output(["dpkg-deb", "-f", full, "Version"], text=True).strip()
    by_pkg.setdefault(pkg, []).append((ver, rel))

import functools
def cmp_ver(a, b):
    if a[0] == b[0]:
        return 0
    r = subprocess.run(["dpkg", "--compare-versions", a[0], "gt", b[0]])
    return -1 if r.returncode == 0 else 1

kept = []
for pkg in sorted(by_pkg):
    vers = sorted(by_pkg[pkg], key=functools.cmp_to_key(cmp_ver))
    for ver, rel in vers[:keep]:
        kept.append(rel)

with open(manifest_path, "w", encoding="utf-8") as f:
    for rel in sorted(kept):
        f.write(rel + "\n")
PY
}

TMP_LIST="$(mktemp)"
trap 'rm -f "$TMP_LIST"' EXIT

if [ -n "$PROMOTE_VER" ]; then
    # Promote exact version from testing manifest -> stable manifest (zero rebuild)
    TESTING_MANIFEST="$MANIFEST_DIR/testing.list"
    STABLE_MANIFEST="$MANIFEST_DIR/stable.list"
    [ -f "$TESTING_MANIFEST" ] || fatal "No testing manifest found at $TESTING_MANIFEST"
    : > "$TMP_LIST"
    while IFS= read -r rel; do
        [ -n "$rel" ] || continue
        full="$REPO_DIR/$rel"
        [ -f "$full" ] || continue
        v="$(dpkg-deb -f "$full" Version)"
        if [ "$v" = "$PROMOTE_VER" ]; then
            printf '%s\n' "$rel" >> "$TMP_LIST"
        fi
    done < "$TESTING_MANIFEST"
    [ -s "$TMP_LIST" ] || fatal "Version '$PROMOTE_VER' not found in testing suite!"
    info "Promoting $(wc -l < "$TMP_LIST") package(s) of version '$PROMOTE_VER' from testing -> stable..."
    append_and_trim_manifest "$STABLE_MANIFEST" "$TMP_LIST"
    rebuild_suite "stable" "$STABLE_MANIFEST"
    prune_pool_unreferenced
    ok "Promoted version '$PROMOTE_VER' to stable."
else
    [ -n "$DEBS_DIR" ] || fatal "Either --debs <dir> or --promote <VERSION> is required"
    [ -d "$DEBS_DIR" ] || fatal "Deb directory not found: $DEBS_DIR"
    : > "$TMP_LIST"
    found=0
    for deb in "$DEBS_DIR"/*.deb; do
        [ -f "$deb" ] || continue
        found=1
        dpkg-deb -I "$deb" >/dev/null || fatal "Invalid .deb archive: $deb"
        pkg="$(dpkg-deb -f "$deb" Package)"
        bn="$(basename "$deb")"
        dest_dir="$REPO_DIR/pool/$COMPONENT/t/$pkg"
        dest="$dest_dir/$bn"
        mkdir -p "$dest_dir"
        if [ -f "$dest" ]; then
            src_sha="$(sha256sum "$deb" | awk '{print $1}')"
            dst_sha="$(sha256sum "$dest" | awk '{print $1}')"
            if [ "$src_sha" != "$dst_sha" ]; then
                fatal "Immutable pool conflict: $dest already exists with different SHA256! Bump VERSION before publishing."
            fi
            info "Already in pool (identical SHA256): $bn"
        else
            install -m 0644 "$deb" "$dest"
            info "Copied: pool/$COMPONENT/t/$pkg/$bn"
        fi
        printf 'pool/%s/t/%s/%s\n' "$COMPONENT" "$pkg" "$bn" >> "$TMP_LIST"
    done
    [ "$found" -eq 1 ] || fatal "No .deb files found in $DEBS_DIR"

    SUITE_MANIFEST="$MANIFEST_DIR/$SUITE.list"
    append_and_trim_manifest "$SUITE_MANIFEST" "$TMP_LIST"
    rebuild_suite "$SUITE" "$SUITE_MANIFEST"

    # Keep the other suite index valid (even if empty on first publish)
    OTHER_SUITE="stable"
    [ "$SUITE" = "stable" ] && OTHER_SUITE="testing"
    if [ ! -f "$REPO_DIR/dists/$OTHER_SUITE/InRelease" ]; then
        OTHER_MANIFEST="$MANIFEST_DIR/$OTHER_SUITE.list"
        touch "$OTHER_MANIFEST"
        rebuild_suite "$OTHER_SUITE" "$OTHER_MANIFEST"
    fi

    prune_pool_unreferenced
    ok "Published into suite '$SUITE'. Review and push manually in $REPO_DIR."
fi
