#!/bin/sh
set -eu
export WINEPREFIX="${WINEPREFIX:-/config/wine}"
export DISPLAY="${DISPLAY:-:0}"
if [ "${STREAMFAB_X11_FLUSH:-1}" = 1 ] &&
   [ -r /opt/streamfab/lib/x86_64-linux-gnu/libstreamfab-x11-flush.so ]; then
    export LD_PRELOAD="/opt/streamfab/\$LIB/libstreamfab-x11-flush.so${LD_PRELOAD:+:$LD_PRELOAD}"
fi
mode=${1:-show}
shift || true
case "$mode" in
    show|recover|daemon|watch|tray-on|tray-off|resize) set -- "--$mode" "$@" ;;
    inspect)
        [ "$#" -eq 1 ] || { echo 'Usage: streamfab-control inspect REPORT_PATH' >&2; exit 2; }
        set -- --inspect "$(winepath -w "$1")" ;;
    *) echo 'Usage: streamfab-control show|recover|daemon|tray-on|tray-off|resize|inspect' >&2; exit 2 ;;
esac
if [ -n "${STREAMFAB_EXE:-}" ]; then
    set -- "$@" --app "$(winepath -w "$STREAMFAB_EXE")"
fi
exec wine explorer "/desktop=StreamFab,$(/usr/local/bin/streamfab-desktop-size)" \
    'Z:\opt\streamfab\StreamFabControl.exe' "$@"
