#!/bin/sh
set -eu
selection=original
if [ "${STREAMFAB_TEMP_FILE_FIX:-}" = true ]; then
    selection=patched
fi
for arch in x86_64 i386; do
    cp "/opt/streamfab-msvcrt/$selection/$arch/msvcrt.dll" "/opt/wine-devel/lib/wine/$arch-windows/msvcrt.dll"
done
echo "Wine temporary-file compatibility: $selection DLLs selected."
exec /init "$@"
