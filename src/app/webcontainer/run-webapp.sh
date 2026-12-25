#!/bin/bash
set -e

SCRIPT_PATH="$(readlink -f "${BASH_SOURCE[0]}" 2>/dev/null || echo "${BASH_SOURCE[0]}")"
SCRIPT_DIR="$(cd "$(dirname "$SCRIPT_PATH")" && pwd -P)"
WEBAPP_BIN="$SCRIPT_DIR/bin/webapp-container"
MORPH_LOG_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/morph-browser"
mkdir -p "$MORPH_LOG_DIR" 2>/dev/null || MORPH_LOG_DIR="${TMPDIR:-/tmp}"
MORPH_WEBAPP_LOG="$MORPH_LOG_DIR/last-webapp-run.log"

detach_webapp() {
    if command -v setsid >/dev/null 2>&1 && setsid --help 2>&1 | grep -qE '(-f|--fork)'; then
        exec setsid -f "$WEBAPP_BIN" "$@" </dev/null >>"$MORPH_WEBAPP_LOG" 2>&1
    else
        nohup "$WEBAPP_BIN" "$@" </dev/null >>"$MORPH_WEBAPP_LOG" 2>&1 &
        exit 0
    fi
}

if [ "${_MORPH_WEBAPP_IN_SCOPE:-0}" = "1" ]; then
    unset _MORPH_WEBAPP_IN_SCOPE
    cd "$SCRIPT_DIR"
    detach_webapp "$@"
fi

if [ ! -x "$WEBAPP_BIN" ]; then
    echo "Error: executable not found: $WEBAPP_BIN" >&2
    exit 1
fi

# Prevent qtmir from attaching standalone site shortcuts to a parent touch app
# (such as lomiri-terminal-app), and bind to the shortcut's own non-touch
# .desktop file when launched via --app-id=morph-shortcut-*.
unset DESKTOP_FILE_HINT APP_ID APP_DESKTOP_FILE_PATH LOMIRI_APP_LAUNCH_ARCH

export MORPH_BUNDLE_DIR="$SCRIPT_DIR"
export LD_LIBRARY_PATH="$SCRIPT_DIR/lib:$SCRIPT_DIR/qml/Morph/Web${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$SCRIPT_DIR/plugins"
export QML_IMPORT_PATH="$SCRIPT_DIR/qml"
export QML2_IMPORT_PATH="$SCRIPT_DIR/qml"
export QTWEBENGINEPROCESS_PATH="$SCRIPT_DIR/bin/QtWebEngineProcess"
export QTWEBENGINE_RESOURCES_PATH="$SCRIPT_DIR/resources"
export QT_QUICK_CONTROLS_STYLE="${QT_QUICK_CONTROLS_STYLE:-Fusion}"
if [ -z "${QT_QPA_PLATFORM:-}" ] && [ -z "${WAYLAND_DISPLAY:-}" ] && [ -n "${DISPLAY:-}" ]; then
    export QT_QPA_PLATFORM="xcb"
fi
if [ -z "${SSL_CERT_FILE:-}" ]; then
    for ca in /etc/ssl/certs/ca-certificates.crt /etc/pki/tls/certs/ca-bundle.crt /etc/ssl/ca-bundle.pem /etc/ssl/cert.pem; do
        if [ -f "$ca" ]; then
            export SSL_CERT_FILE="$ca"
            break
        fi
    done
fi
case "${XDG_CURRENT_DESKTOP:-}:${DESKTOP_SESSION:-}" in
    *Lomiri*|*lomiri*)
        export QT_IM_MODULE="${QT_IM_MODULE:-maliit}"
        ;;
esac
export MORPH_BROWSER_DIR="$SCRIPT_DIR/share/morph-browser"
export MORPH_BROWSER_IMPORTS_DIR="$SCRIPT_DIR/qml"
export MORPH_BROWSER_LOCALE_DIR="$SCRIPT_DIR/share/locale"

if [ -f "$SCRIPT_DIR/compat-libs.sh" ]; then
    . "$SCRIPT_DIR/compat-libs.sh"
    morph_setup_compat_libs "$SCRIPT_DIR"
    morph_sanitize_qt_env "$SCRIPT_DIR"
    morph_preflight "$SCRIPT_DIR" "$WEBAPP_BIN" "$SCRIPT_DIR/bin/QtWebEngineProcess" || exit 1
fi

shortcut_app_id=""
for arg in "$@"; do
    case "$arg" in
        -h|--help|-v|--version)
            cd "$SCRIPT_DIR"
            exec "$WEBAPP_BIN" "$@"
            ;;
        --app-id=morph-shortcut-*)
            shortcut_app_id="${arg#--app-id=}"
            ;;
    esac
done

if [ -n "$shortcut_app_id" ]; then
    data_home="${XDG_DATA_HOME:-$HOME/.local/share}"
    if [ -f "$data_home/applications/${shortcut_app_id}.desktop" ]; then
        export DESKTOP_FILE_HINT="${shortcut_app_id}.desktop"
    fi
fi

if [ "${MORPH_BROWSER_FOREGROUND:-0}" = "1" ]; then
    cd "$SCRIPT_DIR"
    exec "$WEBAPP_BIN" "$@"
fi

: > "$MORPH_WEBAPP_LOG" 2>/dev/null || true
cd "$SCRIPT_DIR"
if command -v systemd-run >/dev/null 2>&1 \
    && { [ -S "${XDG_RUNTIME_DIR:-/nonexistent}/systemd/private" ] \
         || [ -S "${XDG_RUNTIME_DIR:-/nonexistent}/bus" ]; }; then
    scope_unit="morph-webapp-$$-$(date +%s%N 2>/dev/null || echo 0)"
    if _MORPH_WEBAPP_IN_SCOPE=1 systemd-run --user --scope --quiet \
            --slice=app.slice \
            --unit="$scope_unit" \
            --description="Morph WebApp Container" \
            "$SCRIPT_DIR/run-webapp.sh" "$@" </dev/null >>"$MORPH_WEBAPP_LOG" 2>&1; then
        exit 0
    fi
fi

detach_webapp "$@"
