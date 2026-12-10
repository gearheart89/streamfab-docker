#!/bin/sh
set -eu
export WINEPREFIX=/tmp/streamfab-wineboot-fixture
export WINEDLLOVERRIDES=mscoree,mshtml=d WINEDEBUG=-all
mkdir -p "$WINEPREFIX"
marker=/tmp/streamfab-wineboot-startup-marker
wineboot -i >/tmp/wineboot-fixture-init.log 2>&1
wine reg add 'HKCU\Software\Microsoft\Windows\CurrentVersion\Run' /v StreamFabFixture /t REG_SZ /d 'Z:\opt\wineboot-startup-fixture.exe' /f >/tmp/wineboot-fixture-reg.log 2>&1
rm -f "$marker"
wineboot -e >/tmp/wineboot-fixture-reboot.log 2>&1
i=0
while [ ! -f "$marker" ] && [ "$i" -lt 30 ]; do sleep 1; i=$((i+1)); done
if [ ! -f "$marker" ]; then echo 'wineboot -e did not run the fixture startup entry'; exit 1; fi
rm -f "$marker"
wineboot -e -s >/tmp/wineboot-fixture-shutdown.log 2>&1
sleep 5
if [ -f "$marker" ]; then echo 'wineboot -e -s unexpectedly ran the startup entry'; exit 1; fi
echo 'PASS: wineboot -e ran the startup entry; -e -s did not.'
