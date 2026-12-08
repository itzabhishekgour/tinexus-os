#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Read-only Tinexus OS P0 security baseline verification script (safe for user or root)
set -u

PASS_COUNT=0
WARN_COUNT=0
FAIL_COUNT=0

pass() {
    printf '[PASS] %s\n' "$1"
    PASS_COUNT=$((PASS_COUNT + 1))
}

warn() {
    printf '[WARN] %s\n' "$1"
    WARN_COUNT=$((WARN_COUNT + 1))
}

fail() {
    printf '[FAIL] %s\n' "$1"
    FAIL_COUNT=$((FAIL_COUNT + 1))
}

info() {
    printf '[INFO] %s\n' "$1"
}

check_root_nonwritable() {
    local target="$1"
    local kind="$2"
    if [ ! -e "$target" ]; then
        fail "$target does not exist"
        return 1
    fi
    if [ -L "$target" ]; then
        fail "$target must not be a symlink"
        return 1
    fi
    if [ "$kind" = "dir" ] && [ ! -d "$target" ]; then
        fail "$target is not a directory"
        return 1
    fi
    if [ "$kind" = "file" ] && [ ! -f "$target" ]; then
        fail "$target is not a regular file"
        return 1
    fi

    local owner mode_oct
    owner="$(stat -c '%u' "$target" 2>/dev/null || echo '')"
    mode_oct="$(stat -c '%a' "$target" 2>/dev/null || echo '777')"
    if [ "$owner" != "0" ]; then
        fail "$target owned by uid=$owner (expected 0/root)"
        return 1
    fi
    if [ $(( 0${mode_oct} & 022 )) -ne 0 ]; then
        fail "$target has group/other write permissions (mode $mode_oct)"
        return 1
    fi
    pass "$target owned by root and not group/other writable (mode $mode_oct)"
    return 0
}

echo "=== Tinexus Security Baseline Check ==="

# 1. File capabilities audit
if command -v getcap >/dev/null 2>&1; then
    caps_all="$(getcap -r /usr 2>/dev/null || true)"
    bad_caps="$(printf '%s\n' "$caps_all" | grep -E '/(ip|iw|dhclient|wpa_supplicant|udhcpc|busybox)\b' || true)"
    if [ -n "$bad_caps" ]; then
        fail "Disallowed network file capabilities found:"
        printf '%s\n' "$bad_caps"
    else
        pass "No file capabilities on ip/iw/dhclient/wpa_supplicant/udhcpc/busybox"
    fi
    other_caps="$(printf '%s\n' "$caps_all" | grep -Ev '/(ip|iw|dhclient|wpa_supplicant|udhcpc|busybox)\b' || true)"
    if [ -n "$other_caps" ]; then
        info "Other files in /usr with file capabilities:"
        printf '%s\n' "$other_caps"
    else
        info "No other files in /usr with file capabilities"
    fi
else
    info "getcap not installed on this host; skipping capability scan"
fi

# 2. /run/tinexus directory & hardware.env
check_root_nonwritable "/run/tinexus" "dir"
check_root_nonwritable "/run/tinexus/hardware.env" "file"
if [ -d "/run/tinexus" ]; then
    nonroot_run_tinexus="$(find /run/tinexus ! -uid 0 2>/dev/null || true)"
    if [ -n "$nonroot_run_tinexus" ]; then
        fail "Non-root owned entries found inside /run/tinexus:"
        printf '%s\n' "$nonroot_run_tinexus"
    else
        pass "All entries inside /run/tinexus are owned by root"
    fi
fi

# 3. PAM tinexus-session must not use pam_permit on auth
PAM_SESSION="/etc/pam.d/tinexus-session"
if [ ! -f "$PAM_SESSION" ]; then
    fail "$PAM_SESSION does not exist"
elif grep -Eq '^[[:space:]]*auth[[:space:]].*pam_permit' "$PAM_SESSION"; then
    fail "$PAM_SESSION still contains pam_permit on an auth line"
else
    pass "$PAM_SESSION contains no pam_permit auth line"
fi

# 4. Setuid binary audit
setuid_list="$(find /usr /bin /sbin -xdev -perm -4000 2>/dev/null | sort -u || true)"
tinexus_suid="$(printf '%s\n' "$setuid_list" | grep -E '/tinexus-' || true)"
if [ -n "$tinexus_suid" ]; then
    info "tinexus-* setuid binaries currently present:"
    printf '%s\n' "$tinexus_suid"
else
    info "No tinexus-* setuid binaries present"
fi

allow_re='^/(usr/)?(bin|sbin|lib|libexec)/.*(su|sudo|mount|umount|passwd|chfn|chsh|gpasswd|newgrp|pkexec|polkit-agent-helper-1|dbus-daemon-launch-helper|ssh-keysign|fusermount3?|unix_chkpwd|pppd|ntfs-3g|chrome-sandbox)$'
unexpected_suid="$(printf '%s\n' "$setuid_list" | grep -Ev "$allow_re" || true)"
if [ -n "$unexpected_suid" ]; then
    fail "Non-allowlisted setuid binaries detected:"
    printf '%s\n' "$unexpected_suid"
else
    pass "All discovered setuid binaries are within the expected allowlist"
fi

# 5. Kernel AppArmor unprivileged userns restriction
if command -v sysctl >/dev/null 2>&1; then
    userns_val="$(sysctl -n kernel.apparmor_restrict_unprivileged_userns 2>/dev/null || echo 'missing')"
    if [ "$userns_val" = "1" ]; then
        pass "sysctl kernel.apparmor_restrict_unprivileged_userns = 1"
    else
        warn "sysctl kernel.apparmor_restrict_unprivileged_userns = $userns_val — restriction off; needs apparmor package + profiles first (see KNOWN_ISSUES.md)"
    fi
else
    info "sysctl command unavailable; skipping userns check"
fi

# 6. Minimum password length constant in source (only when run inside repo)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
POLICY_HDR="$REPO_ROOT/src/settings-ui/include/settings/PasswordPolicy.hpp"
if [ -d "$REPO_ROOT/src/settings-ui" ]; then
    if [ -f "$POLICY_HDR" ] && grep -Eq 'kMinPasswordLength[[:space:]]*=[[:space:]]*8;' "$POLICY_HDR"; then
        pass "Source defines kMinPasswordLength = 8 in src/settings-ui/include/settings/PasswordPolicy.hpp"
    else
        fail "kMinPasswordLength = 8 missing from $POLICY_HDR"
    fi
fi

echo "=== Summary: PASS=$PASS_COUNT WARN=$WARN_COUNT FAIL=$FAIL_COUNT ==="
[ "$FAIL_COUNT" -eq 0 ]
