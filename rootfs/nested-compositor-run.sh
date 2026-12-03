#!/bin/sh
set -eu
if [ "${STREAMFAB_NESTED_COMPOSITOR:-}" != true ] ||
   [ "${STREAMFAB_VIRTUAL_DESKTOP:-1}" != 1 ]; then
    exec sleep infinity
fi
exec /usr/bin/python3 /opt/streamfab/nested-supervisor.py
