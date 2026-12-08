#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Shared modules.dep transitive closure resolver & initramfs module stager.

compute_module_closure() {
    local modules_dep="$1"
    shift || true
    [ -f "$modules_dep" ] || return 1

    awk -v roots="$*" '
    function base_name(p,    arr, n) {
        n = split(p, arr, "/")
        return arr[n]
    }
    function strip_mod_ext(b) {
        sub(/\.(zst|xz|gz)$/, "", b)
        sub(/\.ko$/, "", b)
        return b
    }
    function norm_key(p,    b) {
        b = strip_mod_ext(base_name(p))
        gsub(/-/, "_", b)
        return b
    }
    function glob_to_regex(g,    r) {
        r = g
        gsub(/\./, "\\.", r)
        gsub(/\*/, ".*", r)
        return "^" r "$"
    }
    function visit(k,    n, i, darr, dkey) {
        if (visited[k] || visiting[k]) return
        if (!(k in modpath)) return
        visiting[k] = 1
        n = split(deps_raw[k], darr, /[ \t]+/)
        for (i = 1; i <= n; i++) {
            if (darr[i] == "") continue
            dkey = norm_key(darr[i])
            visit(dkey)
        }
        visiting[k] = 0
        visited[k] = 1
        order[++order_n] = k
    }
    {
        line = $0
        sub(/\r$/, "", line)
        colon = index(line, ":")
        if (colon == 0) next
        lhs = substr(line, 1, colon - 1)
        gsub(/^[ \t]+|[ \t]+$/, "", lhs)
        rhs = substr(line, colon + 1)
        gsub(/^[ \t]+|[ \t]+$/, "", rhs)
        if (lhs == "") next
        k = norm_key(lhs)
        modpath[k] = lhs
        modname[k] = strip_mod_ext(base_name(lhs))
        deps_raw[k] = rhs
        all_keys[++key_count] = k
    }
    END {
        rn = split(roots, rarr, /[ \t]+/)
        for (ri = 1; ri <= rn; ri++) {
            r = rarr[ri]
            if (r == "") continue
            if (index(r, "*") > 0) {
                pat = glob_to_regex(r)
                pat_norm = pat
                gsub(/-/, "_", pat_norm)
                for (ki = 1; ki <= key_count; ki++) {
                    ck = all_keys[ki]
                    if (modname[ck] ~ pat || ck ~ pat_norm) {
                        visit(ck)
                    }
                }
            } else {
                visit(norm_key(r))
            }
        }
        for (oi = 1; oi <= order_n; oi++) {
            k = order[oi]
            dn = split(deps_raw[k], darr, /[ \t]+/)
            dep_line = ""
            for (di = 1; di <= dn; di++) {
                if (darr[di] == "") continue
                dk = norm_key(darr[di])
                if (dk in modname) {
                    dep_line = (dep_line == "" ? modname[dk] ".ko" : dep_line " " modname[dk] ".ko")
                }
            }
            printf "%s\t%s\t%s\n", modname[k], modpath[k], dep_line
        }
    }' "$modules_dep"
}

stage_modules_from_closure() {
    local mod_src_dir="$1"
    local stage_dir="$2"
    local kver="$3"
    local zstd_chroot="${4:-}"
    local order_out_file="${5:-}"
    shift 5 || true
    local -a roots=("$@")

    local dep_file="$mod_src_dir/modules.dep"
    [ -f "$dep_file" ] || return 1

    mkdir -p "$stage_dir/lib/modules/$kver" "$stage_dir/lib/modules"
    local stage_dep="$stage_dir/lib/modules/$kver/modules.dep"
    local tmp_dep="${stage_dep}.closure.tmp"
    : > "$tmp_dep"
    if [ -n "$order_out_file" ]; then
        mkdir -p "$(dirname "$order_out_file")"
        : > "$order_out_file"
    fi

    while IFS=$'\t' read -r mod_name rel_path dep_list; do
        [ -n "$mod_name" ] || continue
        local src_mod="$mod_src_dir/$rel_path"
        [ -f "$src_mod" ] || continue

        local dst_ver="$stage_dir/lib/modules/$kver/${mod_name}.ko"
        local dst_flat="$stage_dir/lib/modules/${mod_name}.ko"
        if [[ "$src_mod" == *.zst ]]; then
            if command -v zstd >/dev/null 2>&1; then
                zstd -d -f -c "$src_mod" > "$dst_ver" 2>/dev/null || true
            elif [ -n "$zstd_chroot" ] && [ -x "${zstd_chroot}/usr/bin/zstd" ]; then
                local rel_in_chroot="${src_mod#$zstd_chroot}"
                chroot "$zstd_chroot" /usr/bin/zstd -d -f -c "$rel_in_chroot" > "$dst_ver" 2>/dev/null || true
            fi
        elif [[ "$src_mod" == *.xz ]] && command -v xz >/dev/null 2>&1; then
            xz -d -c "$src_mod" > "$dst_ver" 2>/dev/null || true
        elif [[ "$src_mod" == *.gz ]] && command -v gzip >/dev/null 2>&1; then
            gzip -dc "$src_mod" > "$dst_ver" 2>/dev/null || true
        else
            cp -L "$src_mod" "$dst_ver" 2>/dev/null || true
        fi

        if [ -s "$dst_ver" ]; then
            cp -f "$dst_ver" "$dst_flat" 2>/dev/null || true
            if [ -n "$dep_list" ]; then
                printf '%s.ko: %s\n' "$mod_name" "$dep_list" >> "$tmp_dep"
            else
                printf '%s.ko:\n' "$mod_name" >> "$tmp_dep"
            fi
            if [ -n "$order_out_file" ]; then
                printf '%s\n' "$mod_name" >> "$order_out_file"
            fi
        fi
    done < <(compute_module_closure "$dep_file" "${roots[@]}")

    # Merge any pre-existing modules.dep entries while keeping closure entries canonical
    if [ -f "$stage_dep" ]; then
        awk -F: 'FNR==NR { seen[$1]=1; print; next } !($1 in seen) { print }' "$tmp_dep" "$stage_dep" > "${stage_dep}.merged"
        mv -f "${stage_dep}.merged" "$stage_dep"
        rm -f "$tmp_dep"
    else
        mv -f "$tmp_dep" "$stage_dep"
    fi
}
