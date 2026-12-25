#!/bin/bash
# Sourced by run.sh / run-webapp.sh of the portable Morph Browser bundle.
# Provides:
#   morph_setup_compat_libs ROOT  - exposes lib-fallback/* libraries ONLY when the
#                                   host system does not already provide a 64-bit
#                                   (x86-64) copy on disk. Host GPU/driver stack
#                                   and NSS/TLS stack always win when present.
#   morph_sanitize_qt_env ROOT    - clears incompatible host Qt style/theme overrides.
#   morph_preflight ROOT BIN...   - verifies architecture, glibc version, display,
#                                   and unresolved shared libraries across the
#                                   main binary, helper binaries, and active QPA.

MORPH_MIN_GLIBC="2.38"

# Collect host 64-bit (x86-64) SONAMEs whose target file actually exists on disk.
morph_host_soname_list() {
    local lc=""
    if command -v ldconfig >/dev/null 2>&1; then
        lc="$(command -v ldconfig)"
    elif [ -x /sbin/ldconfig ]; then
        lc=/sbin/ldconfig
    elif [ -x /usr/sbin/ldconfig ]; then
        lc=/usr/sbin/ldconfig
    fi

    if [ -n "$lc" ]; then
        local lc_out=""
        if lc_out="$("$lc" -p 2>/dev/null)" && [ -n "$lc_out" ]; then
            # Only accept 64-bit x86-64 entries so 32-bit multilib libs never shadow fallbacks.
            local so path
            while IFS=$'\t' read -r so path; do
                [ -n "$so" ] && [ -e "$path" ] && printf '%s\n' "$so"
            done < <(printf '%s\n' "$lc_out" | awk 'index($0, "x86-64") && /=>/ {print $1 "\t" $NF}')
            return 0
        fi
    fi

    # Fallback filesystem scan when ldconfig is unavailable (e.g. NixOS/containers).
    local d p
    for d in /lib/x86_64-linux-gnu /usr/lib/x86_64-linux-gnu /lib64 /usr/lib64 /usr/lib; do
        [ -d "$d" ] || continue
        for p in "$d"/*.so "$d"/*.so.*; do
            [ -e "$p" ] || continue
            basename "$p"
        done
    done
}

morph_setup_compat_libs() {
    local root="$1"
    local fb="$root/lib-fallback"
    [ -d "$fb" ] || return 0

    local tag cache
    tag="$(printf '%s' "$root" | cksum | cut -d' ' -f1)"
    cache="${XDG_CACHE_HOME:-$HOME/.cache}/morph-browser/compat-lib-$tag"
    if ! mkdir -p "$cache" 2>/dev/null || [ ! -w "$cache" ]; then
        cache="${TMPDIR:-/tmp}/morph-browser-compat-$(id -u)-$tag"
        mkdir -p "$cache" 2>/dev/null || return 0
    fi

    # Prune any stale symlinks left behind by older bundle versions.
    local old
    for old in "$cache"/*; do
        [ -L "$old" ] || [ -e "$old" ] || continue
        rm -f "$old" 2>/dev/null || true
    done

    declare -A host_has=()
    local so
    while IFS= read -r so; do
        [ -n "$so" ] && host_has["$so"]=1
    done < <(morph_host_soname_list)

    # Treat NSS/NSPR + its internal crypto/trust modules as one atomic group so
    # host libnss3.so is never mixed with bundled libsoftokn3.so / libnssckbi.so.
    local -A nss_group=(
        ["libnss3.so"]=1 ["libnssutil3.so"]=1 ["libsmime3.so"]=1 ["libssl3.so"]=1
        ["libnspr4.so"]=1 ["libplc4.so"]=1 ["libplds4.so"]=1
        ["libsoftokn3.so"]=1 ["libfreebl3.so"]=1 ["libfreeblpriv3.so"]=1
        ["libnssckbi.so"]=1 ["libnssdbm3.so"]=1
    )
    local need_nss_fallback=0
    local core_nss
    for core_nss in libnss3.so libnssutil3.so libsmime3.so libnspr4.so libplc4.so libplds4.so; do
        if [ -z "${host_has[$core_nss]:-}" ]; then
            need_nss_fallback=1
            break
        fi
    done

    local linked=0 f name
    for f in "$fb"/*; do
        [ -e "$f" ] || continue
        name="$(basename "$f")"
        if [ -n "${nss_group[$name]:-}" ]; then
            if [ "$need_nss_fallback" = "1" ]; then
                ln -sfn "$f" "$cache/$name" 2>/dev/null && linked=1
            fi
        elif [ -z "${host_has[$name]:-}" ]; then
            ln -sfn "$f" "$cache/$name" 2>/dev/null && linked=1
        fi
    done

    if [ "$linked" = "1" ]; then
        export MORPH_COMPAT_LIB_DIR="$cache"
        export LD_LIBRARY_PATH="${LD_LIBRARY_PATH:+$LD_LIBRARY_PATH:}$cache"
    else
        unset MORPH_COMPAT_LIB_DIR
    fi
}

morph_sanitize_qt_env() {
    local root="$1"
    # Host Qt styles (kvantum, breeze, qt6ct) built against another Qt version
    # can crash Qt 6.12; Morph Browser always renders with Fusion + Morph.Ui.
    unset QT_STYLE_OVERRIDE
    if [ -n "${QT_QPA_PLATFORMTHEME:-}" ]; then
        local theme_plugin="$root/plugins/platformthemes/libq${QT_QPA_PLATFORMTHEME}.so"
        if [ ! -f "$theme_plugin" ]; then
            unset QT_QPA_PLATFORMTHEME
        fi
    fi
}

morph_detect_glibc_version() {
    local ver=""
    if command -v getconf >/dev/null 2>&1; then
        ver="$(getconf GNU_LIBC_VERSION 2>/dev/null | awk '{print $2}' || true)"
    fi
    if [ -z "$ver" ] && command -v ldd >/dev/null 2>&1; then
        local line
        line="$(ldd --version 2>&1 | head -n 1 || true)"
        case "$line" in
            *[Mm]usl*)
                printf 'musl\n'
                return 0
                ;;
        esac
        ver="$(printf '%s\n' "$line" | grep -oE '[0-9]+\.[0-9]+(\.[0-9]+)?' | tail -n 1 || true)"
    fi
    printf '%s\n' "$ver"
}

morph_preflight() {
    local root="$1"
    shift
    local main_bin="${1:-}"
    [ -x "$main_bin" ] || return 0

    local arch
    arch="$(uname -m 2>/dev/null || echo unknown)"
    if [ "$arch" != "x86_64" ]; then
        echo "Morph Browser: this bundle is built for x86_64, but this device is '$arch'." >&2
        return 1
    fi

    local glibc
    glibc="$(morph_detect_glibc_version)"
    if [ "$glibc" = "musl" ]; then
        echo "Morph Browser: musl libc is not supported (glibc >= $MORPH_MIN_GLIBC is required)." >&2
        return 1
    elif [ -n "$glibc" ]; then
        local lowest
        lowest="$(printf '%s\n%s\n' "$MORPH_MIN_GLIBC" "$glibc" | sort -V | head -n 1)"
        if [ "$lowest" != "$MORPH_MIN_GLIBC" ]; then
            echo "Morph Browser: system glibc $glibc is too old (need >= $MORPH_MIN_GLIBC, e.g. Ubuntu 24.04+, Debian 13+, Fedora 39+)." >&2
            return 1
        fi
    fi

    local targets=("$@")
    # Also verify active Qt platform plugin so QPA load failures are caught upfront.
    if [ -n "${WAYLAND_DISPLAY:-}" ] && [ -f "$root/plugins/platforms/libqwayland.so" ]; then
        targets+=("$root/plugins/platforms/libqwayland.so")
    fi
    if [ -n "${DISPLAY:-}" ] && [ -f "$root/plugins/platforms/libqxcb.so" ]; then
        targets+=("$root/plugins/platforms/libqxcb.so")
    fi

    local missing="" t out
    for t in "${targets[@]}"; do
        [ -e "$t" ] || continue
        out="$(ldd "$t" 2>/dev/null | grep 'not found' | sed 's/^[[:space:]]*//' || true)"
        if [ -n "$out" ]; then
            missing+="$out"$'\n'
        fi
    done

    missing="$(printf '%s' "$missing" | sed '/^$/d' | sort -u)"
    if [ -n "$missing" ]; then
        echo "Morph Browser: missing required system libraries:" >&2
        printf '%s\n' "$missing" | sed 's/^/  /' >&2
        echo "Install the missing graphics/system libraries with your package manager (Ubuntu/Debian: sudo apt install libgl1 libegl1 libx11-6 libxcb1 libdbus-1-3)." >&2
        return 1
    fi
    return 0
}
