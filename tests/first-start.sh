#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/opt/cef-memory" "$work/bin" "$work/prefix"
sed "s|/opt/streamfab|$work/opt|g" rootfs/cef-memory/launch.sh > "$work/launch.sh"
cat > "$work/opt/startapp-core.sh" <<'EOF'
#!/bin/sh
echo started >> "$TEST_WORK/core"
EOF
cat > "$work/bin/python3" <<'EOF'
#!/bin/sh
case "$1" in
  */notice.py) echo "$*" >> "$TEST_WORK/notices"; exit 0 ;;
  *) exit 1 ;;
esac
EOF
chmod +x "$work/opt/startapp-core.sh" "$work/bin/python3"
export TEST_WORK=$work WINEPREFIX="$work/prefix" STREAMFAB_RAM_PATCH=true
STREAMFAB_RAM_PATCH=false PATH="$work/bin:$PATH" sh "$work/launch.sh" 2> "$work/log"
[ -f "$work/core" ] && [ ! -e "$work/notices" ]
if grep -q 'Memory optimization unavailable' "$work/log"; then
    echo 'Disabled memory optimization emitted a warning.' >&2
    exit 1
fi
PATH="$work/bin:$PATH" sh "$work/launch.sh" 2> "$work/log"
[ -f "$work/core" ] && [ ! -e "$work/notices" ]
grep -q 'not installed yet' "$work/log"
mkdir -p "$work/prefix/drive_c/Program Files/DVDFab/StreamFab"
touch "$work/prefix/drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe"
STREAMFAB_RAM_PATCH=false PATH="$work/bin:$PATH" sh "$work/launch.sh" 2> "$work/log"
[ ! -e "$work/notices" ]
if grep -q 'Memory optimization unavailable' "$work/log"; then
    echo 'Disabled memory optimization warned for an installed application.' >&2
    exit 1
fi
PATH="$work/bin:$PATH" sh "$work/launch.sh" 2> "$work/log"
for n in 1 2 3 4 5; do [ -f "$work/notices" ] && break; sleep 1; done
grep -q -- '--notify' "$work/notices"
grep -q 'Memory optimization unavailable' "$work/log"
size=$(STREAMFAB_DESKTOP_SIZE=1920x1080 sh rootfs/desktop-size.sh)
[ "$size" = 1920x1080 ]
size=$(PATH="$work/bin:$PATH" STREAMFAB_DESKTOP_SIZE= sh rootfs/desktop-size.sh)
[ "$size" = 1600x900 ]
if STREAMFAB_DESKTOP_SIZE=invalid sh rootfs/desktop-size.sh >/dev/null 2>&1; then
    echo 'Invalid desktop size was accepted.' >&2
    exit 1
fi
echo 'First-install memory warning checks passed.'
