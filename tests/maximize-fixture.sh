#!/bin/sh
set -eu
export WINEPREFIX=/config/wine WINEARCH=win64
WINEDLLOVERRIDES=mscoree=d wineboot -i
wineserver -w
wine explorer '/desktop=StreamFab,1600x900' 'Z:\opt\maximize-fixture.exe' &
sleep 2
wine explorer '/desktop=StreamFab,1600x900' 'Z:\opt\streamfab\StreamFabControl.exe' --app 'Z:\opt\maximize-fixture.exe' &
exec sleep infinity
