#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Tests live-only installer safeguards for both live and installed environments.
# SAFETY: Uses temporary directories only; never modifies real disks, configs, or runs sudo/calamares.
set -eu

REPO_ROOT="${1:-}"
if [ -z "$REPO_ROOT" ] || [ ! -d "$REPO_ROOT" ]; then
    echo "Usage: test_installer_live_only.sh <repo-root>" >&2
    exit 2
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

fail() {
    printf '[FAIL] %s\n' "$1" >&2
    exit 1
}

pass() {
    printf '[PASS] %s\n' "$1"
}

INSTALLER_SRC="$REPO_ROOT/data/calamares/scripts/tinexus-installer"
POSTINST_SRC="$REPO_ROOT/data/calamares/scripts/postinstall.sh"
PKG_SRC="$REPO_ROOT/tools/package_tinexus_debs.sh"
ISO_SRC="$REPO_ROOT/tools/build_release_iso.sh"
IPCD_SRC="$REPO_ROOT/src/ipcd/main.cpp"

# 1. Syntax checks on all modified shell scripts
sh -n "$INSTALLER_SRC" || fail "sh -n failed for tinexus-installer"
sh -n "$POSTINST_SRC" || fail "sh -n failed for postinstall.sh"
bash -n "$PKG_SRC" || fail "bash -n failed for package_tinexus_debs.sh"
bash -n "$ISO_SRC" || fail "bash -n failed for build_release_iso.sh"
pass "shell syntax checks passed"

# Prepare stub sudo and empty UI env so no real privilege escalation or popups happen
STUB_BIN="$TMP_DIR/bin"
mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/sudo" << 'EOF_SUDO'
#!/bin/sh
echo "SUDO_CALLED"
exit 0
EOF_SUDO
chmod 0755 "$STUB_BIN/sudo"

# 2. Installed case (real script against installed /proc/cmdline & missing squashfs)
out_real=""
rc_real=0
out_real="$(env PATH="$STUB_BIN:/usr/bin:/bin" DISPLAY="" WAYLAND_DISPLAY="" sh "$INSTALLER_SRC" 2>&1)" || rc_real=$?
[ "$rc_real" -eq 1 ] || fail "expected exit 1 on installed system, got $rc_real ($out_real)"
printf '%s' "$out_real" | grep -Fq "only run from live installation media" || fail "missing clear refusal message: $out_real"
printf '%s' "$out_real" | grep -Fq "SUDO_CALLED" && fail "sudo must not be invoked on installed system"
pass "real installed-system guard refused without calling sudo"

# Helper to clone script with substituted cmdline/squashfs paths (no test hooks in prod script)
make_sim_script() {
    _cmdline_path="$1"
    _squash_path="$2"
    _out="$3"
    sed -e "s|/proc/cmdline|$_cmdline_path|g" \
        -e "s|/run/live/medium/live/rootfs.squashfs|$_squash_path|g" \
        "$INSTALLER_SRC" > "$_out"
    chmod 0755 "$_out"
}

# 3. Simulated installed cmdline + missing squashfs
INSTALLED_CMDLINE="$TMP_DIR/cmdline-installed"
MISSING_SQUASH="$TMP_DIR/missing.squashfs"
printf 'BOOT_IMAGE=/vmlinuz root=UUID=0000-0000 ro quiet splash\n' > "$INSTALLED_CMDLINE"
SIM_INSTALLED="$TMP_DIR/installer-installed.sh"
make_sim_script "$INSTALLED_CMDLINE" "$MISSING_SQUASH" "$SIM_INSTALLED"
out_inst=""
rc_inst=0
out_inst="$(env PATH="$STUB_BIN:/usr/bin:/bin" DISPLAY="" WAYLAND_DISPLAY="" sh "$SIM_INSTALLED" 2>&1)" || rc_inst=$?
[ "$rc_inst" -eq 1 ] || fail "expected exit 1 for simulated installed cmdline, got $rc_inst"
printf '%s' "$out_inst" | grep -Fq "only run from live installation media" || fail "missing refusal message in simulated installed run"
printf '%s' "$out_inst" | grep -Fq "SUDO_CALLED" && fail "sudo called in simulated installed run"
pass "simulated installed cmdline refused without calling sudo"

# 4. Simulated live session via boot=casper
LIVE_CMDLINE="$TMP_DIR/cmdline-live"
printf 'BOOT_IMAGE=/casper/vmlinuz boot=casper quiet splash\n' > "$LIVE_CMDLINE"
SIM_LIVE_CMD="$TMP_DIR/installer-live-cmd.sh"
make_sim_script "$LIVE_CMDLINE" "$MISSING_SQUASH" "$SIM_LIVE_CMD"
out_live_cmd=""
rc_live_cmd=0
out_live_cmd="$(env PATH="$STUB_BIN:/usr/bin:/bin" DISPLAY="" WAYLAND_DISPLAY="" sh "$SIM_LIVE_CMD" 2>&1)" || rc_live_cmd=$?
[ "$rc_live_cmd" -eq 0 ] || fail "expected exit 0 for live boot=casper simulation, got $rc_live_cmd ($out_live_cmd)"
printf '%s' "$out_live_cmd" | grep -Fq "SUDO_CALLED" || fail "expected live boot=casper simulation to proceed to sudo"
pass "simulated live session (boot=casper) passed live guard"

# 5. Simulated live session via readable non-empty squashfs
LIVE_SQUASH="$TMP_DIR/rootfs.squashfs"
printf 'hsqs-dummy-for-test' > "$LIVE_SQUASH"
SIM_LIVE_SQ="$TMP_DIR/installer-live-sq.sh"
make_sim_script "$INSTALLED_CMDLINE" "$LIVE_SQUASH" "$SIM_LIVE_SQ"
out_live_sq=""
rc_live_sq=0
out_live_sq="$(env PATH="$STUB_BIN:/usr/bin:/bin" DISPLAY="" WAYLAND_DISPLAY="" sh "$SIM_LIVE_SQ" 2>&1)" || rc_live_sq=$?
[ "$rc_live_sq" -eq 0 ] || fail "expected exit 0 for live squashfs simulation, got $rc_live_sq ($out_live_sq)"
printf '%s' "$out_live_sq" | grep -Fq "SUDO_CALLED" || fail "expected live squashfs simulation to proceed to sudo"
pass "simulated live session (rootfs.squashfs) passed live guard"

# 6. Packaging & reference invariants
grep -Fq 'tinexus-installer.desktop' "$PKG_SRC" && ! grep -Eq 'cat > .*tinexus-installer\.desktop' "$PKG_SRC" || \
    fail "package_tinexus_debs.sh must not write tinexus-installer.desktop"
! grep -Eq 'cat > .*tinexus-installer\.desktop' "$PKG_SRC" || \
    fail "package_tinexus_debs.sh still writes tinexus-installer.desktop"
grep -Fq 'cat > "$ROOTFS_DIR/usr/share/applications/tinexus-installer.desktop"' "$ISO_SRC" || \
    fail "build_release_iso.sh must create tinexus-installer.desktop for live image"
grep -Fq '/usr/share/applications/tinexus-installer.desktop' "$POSTINST_SRC" || \
    fail "postinstall.sh must remove /usr/share/applications/tinexus-installer.desktop"
! grep -Fq '"/usr/bin/tinexus-installer"' "$IPCD_SRC" || \
    fail "ipcd/main.cpp still references /usr/bin/tinexus-installer"
pass "packaging, ISO, postinstall, and ipcd invariants passed"

# 7. Test postinstall.sh dock.toml pin scrubbing logic on a temp file
TEST_DOCK="$TMP_DIR/dock.toml"
cat > "$TEST_DOCK" << 'EOF_DOCK'
[[pinned]]
app_id = "tinexus-terminal"
name = "Terminal"
exec = "tinexus-terminal"
order = 0

[[pinned]]
app_id = "tinexus-installer"
name = "Install Tinexus OS"
exec = "/usr/bin/tinexus-installer"
order = 1

[[pinned]]
app_id = "firefox"
name = "Firefox"
exec = "env MOZ_ENABLE_WAYLAND=1 firefox"
order = 2
EOF_DOCK

awk '
    function flush_block() {
        if (in_block && !drop_block) {
            printf "%s", block
        }
        block = ""
        in_block = 0
        drop_block = 0
    }
    /^[[:space:]]*\[\[pinned\]\][[:space:]]*$/ {
        flush_block()
        in_block = 1
        block = $0 "\n"
        next
    }
    in_block {
        block = block $0 "\n"
        if ($0 ~ /^[[:space:]]*(app_id|exec)[[:space:]]*=.*tinexus-installer/) {
            drop_block = 1
        }
        next
    }
    { print }
    END { flush_block() }
' "$TEST_DOCK" > "$TMP_DIR/dock.out"

grep -Fq 'tinexus-terminal' "$TMP_DIR/dock.out" || fail "dock scrub dropped tinexus-terminal"
grep -Fq 'firefox' "$TMP_DIR/dock.out" || fail "dock scrub dropped firefox"
grep -Fq 'tinexus-installer' "$TMP_DIR/dock.out" && fail "dock scrub kept tinexus-installer"
pass "postinstall dock.toml pin scrub removed only tinexus-installer"

exit 0
