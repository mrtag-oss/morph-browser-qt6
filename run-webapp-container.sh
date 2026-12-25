#!/bin/bash
set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
PORTABLE_DIR="$SCRIPT_DIR/morph-browser-portable"
WEBAPP_BIN="$PORTABLE_DIR/bin/webapp-container"

if [ "${_MORPH_WEBAPP_IN_SCOPE:-0}" = "1" ]; then
    unset _MORPH_WEBAPP_IN_SCOPE
    cd "$PORTABLE_DIR"
    if command -v setsid >/dev/null 2>&1; then
        exec setsid -f "$WEBAPP_BIN" "$@" </dev/null >/dev/null 2>&1
    else
        nohup "$WEBAPP_BIN" "$@" </dev/null >/dev/null 2>&1 &
        exit 0
    fi
fi

unset DESKTOP_FILE_HINT APP_ID APP_DESKTOP_FILE_PATH LOMIRI_APP_LAUNCH_ARCH

export LD_LIBRARY_PATH="$PORTABLE_DIR/lib:$PORTABLE_DIR/qml/Morph/Web:$LD_LIBRARY_PATH"
export QT_PLUGIN_PATH="$PORTABLE_DIR/plugins"
export QML_IMPORT_PATH="$PORTABLE_DIR/qml"
export QML2_IMPORT_PATH="$PORTABLE_DIR/qml"
export QTWEBENGINEPROCESS_PATH="$PORTABLE_DIR/bin/QtWebEngineProcess"
export QTWEBENGINE_RESOURCES_PATH="$PORTABLE_DIR/resources"
export QT_QUICK_CONTROLS_STYLE="${QT_QUICK_CONTROLS_STYLE:-Fusion}"
export MORPH_BROWSER_DIR="$PORTABLE_DIR/share/morph-browser"
export MORPH_BROWSER_IMPORTS_DIR="$PORTABLE_DIR/qml"
export MORPH_BROWSER_LOCALE_DIR="$PORTABLE_DIR/share/locale"

for arg in "$@"; do
    case "$arg" in
        -h|--help|-v|--version)
            cd "$PORTABLE_DIR"
            exec "$WEBAPP_BIN" "$@"
            ;;
    esac
done

if [ "${MORPH_BROWSER_FOREGROUND:-0}" = "1" ]; then
    cd "$PORTABLE_DIR"
    exec "$WEBAPP_BIN" "$@"
fi

cd "$PORTABLE_DIR"
if command -v systemd-run >/dev/null 2>&1 \
    && { [ -S "${XDG_RUNTIME_DIR:-/nonexistent}/systemd/private" ] \
         || [ -S "${XDG_RUNTIME_DIR:-/nonexistent}/bus" ]; }; then
    scope_unit="morph-webapp-$$-$(date +%s%N 2>/dev/null || echo 0)"
    if _MORPH_WEBAPP_IN_SCOPE=1 systemd-run --user --scope --quiet \
            --slice=app.slice \
            --unit="$scope_unit" \
            --description="Morph WebApp Container" \
            "$SCRIPT_DIR/run-webapp-container.sh" "$@" </dev/null >/dev/null 2>&1; then
        exit 0
    fi
fi

if command -v setsid >/dev/null 2>&1; then
    exec setsid -f "$WEBAPP_BIN" "$@" </dev/null >/dev/null 2>&1
else
    nohup "$WEBAPP_BIN" "$@" </dev/null >/dev/null 2>&1 &
    exit 0
fi
