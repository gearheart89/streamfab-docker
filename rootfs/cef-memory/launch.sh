#!/bin/sh
set -eu
if [ "${STREAMFAB_RAM_PATCH:-}" != true ]; then
    exec /opt/streamfab/startapp-core.sh "$@"
fi
prefix=${WINEPREFIX:-/config/wine}
export STREAMFAB_CEF_SOURCE="$prefix/drive_c/Program Files/DVDFab/StreamFab/libcef.dll"
export STREAMFAB_CEF_CACHE="$prefix/.streamfab-compat/cef-cache/cef-text"
# Before the first installation there is no browser to optimize.  Preserve the
# warning for an existing installation with missing or unsupported files.
if [ ! -e "$STREAMFAB_CEF_SOURCE" ] &&
   [ ! -f "${STREAMFAB_EXE:-/nonexistent-streamfab-executable}" ] &&
   [ ! -f "$prefix/drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe" ] &&
   [ ! -f "$prefix/drive_c/Program Files/StreamFab/StreamFab64.exe" ]; then
    echo 'StreamFab is not installed yet; memory optimization will be checked at the next startup.' >&2
    export STREAMFAB_MEMORY_DEFERRED=1
    exec /opt/streamfab/startapp-core.sh "$@"
fi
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
