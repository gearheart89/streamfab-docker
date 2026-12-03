#!/bin/sh
# Validate the overall Wine desktop size; the controller reserves the bar area.
set -eu
size=${STREAMFAB_DESKTOP_SIZE:-1600x900}
width=${size%x*}
height=${size#*x}
case "$width:$height" in *[!0-9:]*|:*|*:) echo 'Invalid STREAMFAB_DESKTOP_SIZE' >&2; exit 2 ;; esac
[ "$width" -ge 320 ] && [ "$height" -ge 288 ] &&
    [ "$width" -le 8192 ] && [ "$height" -le 8192 ] || exit 2
printf '%sx%s\n' "$width" "$height"
