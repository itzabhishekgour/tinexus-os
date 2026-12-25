#!/usr/bin/env bash
# Read-only diagnostic script for video playback stalls.
# Makes NO configuration, DNS, NetworkManager, or system clock changes.
# Usage: ./tools/diag_youtube_stall.sh [host]
#   host: optional failing media host (e.g. rr1---sn-xxxx.googlevideo.com)
#         defaults to www.youtube.com

set -u

TARGET_HOST="${1:-www.youtube.com}"
DEFAULT_DNS=""

section() {
    printf '\n=== %s ===\n' "$1"
}

has() {
    command -v "$1" >/dev/null 2>&1
}

section "Metadata"
printf 'timestamp_utc: %s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
printf 'target_host:   %s\n' "$TARGET_HOST"
printf 'kernel:        %s\n' "$(uname -r)"
if [ -r /etc/os-release ]; then
    grep -E '^(PRETTY_NAME|VERSION_ID)=' /etc/os-release || true
fi

section "Clock vs HTTPS Date Header"
printf 'local_utc: '
date -u
if has curl; then
    hdr_date="$(curl -sI --connect-timeout 5 --max-time 10 https://www.google.com 2>/dev/null | awk -F': ' 'tolower($1)=="date"{print $2}' | tr -d '\r' | head -n1)"
    printf 'https_date: %s\n' "${hdr_date:-<unavailable>}"
else
    printf 'https_date: <curl not installed>\n'
fi
if has timedatectl; then
    timedatectl status 2>&1 || true
else
    printf 'timedatectl not installed\n'
fi
if has systemctl; then
    systemctl is-active chrony.service 2>&1 | sed 's/^/chrony_active: /' || true
    if has chronyc; then
        chronyc tracking 2>&1 || true
    fi
fi

section "Resolver Configuration (/etc/resolv.conf)"
ls -la /etc/resolv.conf 2>&1 || true
cat /etc/resolv.conf 2>&1 || true
if [ -r /etc/resolv.conf ]; then
    DEFAULT_DNS="$(awk '/^[[:space:]]*nameserver[[:space:]]+/ {print $2; exit}' /etc/resolv.conf)"
fi
printf 'first_nameserver: %s\n' "${DEFAULT_DNS:-<none>}"

section "NetworkManager & Routes"
if has nmcli; then
    nmcli general status 2>&1 || true
    echo "--- nmcli dev show ---"
    nmcli dev show 2>&1 | grep -E '^(GENERAL\.(DEVICE|TYPE|STATE|CONNECTION|MTU)|IP4\.(ADDRESS|GATEWAY|DNS)|IP6\.(ADDRESS|GATEWAY|DNS))' || true
else
    printf 'nmcli not installed\n'
fi
if has ip; then
    echo "--- ip route ---"
    ip route 2>&1 || true
    echo "--- ip -6 route ---"
    ip -6 route 2>&1 || true
fi

section "Repeated DNS Lookups (5x): system/DHCP vs 1.1.1.1"
for i in 1 2 3 4 5; do
    printf -- '-- attempt %d (target=%s) --\n' "$i" "$TARGET_HOST"
    if has dig; then
        printf 'system_dns: '
        dig +time=3 +tries=1 +noall +answer +stats "$TARGET_HOST" A 2>&1 | grep -E 'IN[[:space:]]+A|Query time:|SERVER:|status:|timed out' | tr '\n' ' ' || true
        echo
        if [ -n "$DEFAULT_DNS" ]; then
            printf 'dhcp_dns(%s): ' "$DEFAULT_DNS"
            dig @"$DEFAULT_DNS" +time=3 +tries=1 +noall +answer +stats "$TARGET_HOST" A 2>&1 | grep -E 'IN[[:space:]]+A|Query time:|SERVER:|status:|timed out' | tr '\n' ' ' || true
            echo
        fi
        printf 'dns_1.1.1.1: '
        dig @1.1.1.1 +time=3 +tries=1 +noall +answer +stats "$TARGET_HOST" A 2>&1 | grep -E 'IN[[:space:]]+A|Query time:|SERVER:|status:|timed out' | tr '\n' ' ' || true
        echo
        printf 'dns_1.1.1.1_AAAA: '
        dig @1.1.1.1 +time=3 +tries=1 +noall +answer +stats "$TARGET_HOST" AAAA 2>&1 | grep -E 'IN[[:space:]]+AAAA|Query time:|SERVER:|status:|timed out' | tr '\n' ' ' || true
        echo
    elif has getent; then
        printf 'getent_ahosts: '
        if has python3; then
            python3 - "$TARGET_HOST" << 'PY'
import socket, sys, time
host = sys.argv[1]
t0 = time.monotonic()
try:
    infos = socket.getaddrinfo(host, 443, type=socket.SOCK_STREAM)
    dt = (time.monotonic() - t0) * 1000.0
    addrs = sorted({i[4][0] for i in infos})
    print(f"{dt:.1f}ms -> {', '.join(addrs)}")
except Exception as e:
    dt = (time.monotonic() - t0) * 1000.0
    print(f"{dt:.1f}ms ERROR: {e}")
PY
        else
            getent ahosts "$TARGET_HOST" 2>&1 | awk '{print $1}' | sort -u | tr '\n' ' ' || true
            echo
        fi
    else
        printf 'neither dig nor getent installed\n'
    fi
    sleep 1
done

section "IPv4 vs IPv6 HTTPS Probe (curl)"
if has curl; then
    CURL_FMT='http_code=%{http_code} remote_ip=%{remote_ip} dns=%{time_namelookup}s connect=%{time_connect}s tls=%{time_appconnect}s ttfb=%{time_starttransfer}s total=%{time_total}s\n'
    printf 'IPv4 (-4): '
    curl -4 -sS -o /dev/null -I --connect-timeout 5 --max-time 10 -w "$CURL_FMT" "https://${TARGET_HOST}/" 2>&1 || true
    printf 'IPv6 (-6): '
    curl -6 -sS -o /dev/null -I --connect-timeout 5 --max-time 10 -w "$CURL_FMT" "https://${TARGET_HOST}/" 2>&1 || true
else
    printf 'curl not installed\n'
fi

section "Active HTTPS Sockets (TCP/QUIC)"
if has ss; then
    echo "--- ss -ti (dport = 443, first 25 lines) ---"
    ss -ti 'dport = :443' 2>&1 | head -n 25 || true
    echo "--- ss -u (dport = 443, first 15 lines) ---"
    ss -u -n 'dport = :443' 2>&1 | head -n 15 || true
else
    printf 'ss not installed\n'
fi

section "Recent Network / Time Journal Lines"
if has journalctl; then
    journalctl -b --no-pager -n 40 -u NetworkManager -u chrony -u systemd-timesyncd 2>&1 || true
else
    printf 'journalctl not installed\n'
fi

section "Done (no system settings were modified)"
