#!/bin/sh
set -eu
if [ "${STREAMFAB_RAM_PATCH:-}" != true ]; then
    exec /opt/streamfab/startapp-core.sh "$@"
fi
export STREAMFAB_CEF_SOURCE='/config/wine/drive_c/Program Files/DVDFab/StreamFab/libcef.dll'
export STREAMFAB_CEF_CACHE='/config/wine/.streamfab-compat/cef-cache/cef-text'
if [ -r /opt/streamfab/cef-memory/map.so ] &&
   STREAMFAB_CEF_IDENTITY=$(python3 /opt/streamfab/cef-memory/prepare.py "$STREAMFAB_CEF_SOURCE" "$(dirname "$STREAMFAB_CEF_CACHE")"); then
    export STREAMFAB_CEF_IDENTITY
    export LD_PRELOAD="/opt/streamfab/cef-memory/map.so${LD_PRELOAD:+:$LD_PRELOAD}"
    echo 'StreamFab memory optimization enabled.' >&2
    python3 /opt/streamfab/cef-memory/notice.py &
else
    echo 'Memory optimization unavailable; using normal Wine loader.' >&2
    python3 /opt/streamfab/cef-memory/notice.py --notify &
fi
exec /opt/streamfab/startapp-core.sh "$@"
