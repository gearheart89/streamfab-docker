#!/bin/sh
set -eu
if [ "${STREAMFAB_RECOVERY_CONTROLS:-1}" != 1 ] ||
   [ "${STREAMFAB_VIRTUAL_DESKTOP:-1}" != 1 ]; then
    exec sleep infinity
fi
exec /usr/bin/python3 /opt/streamfab/recovery-panel.py
