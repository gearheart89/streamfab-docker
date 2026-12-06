#!/bin/sh
set -eu

export WINEPREFIX="${WINEPREFIX:-/config/wine}"
export WINEARCH=win64
mkdir -p "$WINEPREFIX"

# A second instance must never modify this prefix while an updater is running.
exec 9>"$WINEPREFIX/.streamfab.lock"
if ! flock -n 9; then
    echo 'Another StreamFab session is using this Wine prefix.' >&2
    exit 1
fi

# Wine/CEF leaves X11 output buffered on some drawing threads. Use server-side
# GDI and submit X requests promptly without XSynchronize's server round trips.
# $LIB is expanded by the dynamic loader for each Wine process architecture.
x11_graphics=
if [ -r /opt/streamfab/lib/x86_64-linux-gnu/libstreamfab-x11-flush.so ] &&
   [ -r /opt/streamfab/lib/i386-linux-gnu/libstreamfab-x11-flush.so ]; then
    if [ "${STREAMFAB_X11_FLUSH:-}" = true ]; then
        export LD_PRELOAD="/opt/streamfab/\$LIB/libstreamfab-x11-flush.so${LD_PRELOAD:+:$LD_PRELOAD}"
        x11_graphics=N
        echo 'Using server-side Wine GDI with prompt X11 drawing submission.'
    else
        x11_graphics=Y
    fi
fi

shutdown() {
    trap '' TERM INT
    if [ -n "${STREAMFAB_SETUP_SESSION:-}" ]; then
        : > "$STREAMFAB_SETUP_SESSION/cancel" || true
    fi
    echo 'Asking Windows applications to close...'
    wineboot -e || true
    wineserver -w || true
    exit 0
}
trap shutdown TERM INT
postinstall_restart=0
trap 'postinstall_restart=1' USR1
launch_windows() {
    if [ "${STREAMFAB_VIRTUAL_DESKTOP:-1}" = 1 ]; then
        # Keeping Wine's windows inside one desktop avoids the input/redraw
        # failure observed with separately managed Wine/Openbox windows.
        windows_target=$(winepath -w "$1")
        shift
        desktop_size=${STREAMFAB_DESKTOP_SIZE:-1600x900}
        if [ -x /usr/local/bin/streamfab-desktop-size ]; then
            desktop_size=$(/usr/local/bin/streamfab-desktop-size)
        fi
        wine explorer "/desktop=StreamFab,$desktop_size" "$windows_target" "$@"
    else
        wine "$@"
    fi
}

idle() {
    echo "$1"
    echo 'The desktop remains available. Restart the container to try again.'
    while :; do
        sleep 3600 &
        wait "$!" || true
    done
}

wait_for_windows() {
    # The launcher can exit while StreamUpdate.exe or another child stays alive.
    # Keep the container and desktop running throughout that handoff.
    wineserver -w &
    wait "$!"
}

find_app() {
    if [ -n "${STREAMFAB_EXE:-}" ]; then
        [ -f "$STREAMFAB_EXE" ] && printf '%s\n' "$STREAMFAB_EXE"
        return
    fi
    for candidate in \
        "$WINEPREFIX/drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe" \
        "$WINEPREFIX/drive_c/Program Files/StreamFab/StreamFab64.exe"; do
        if [ -f "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 1
}

if [ ! -f "$WINEPREFIX/system.reg" ]; then
    echo 'Creating the persistent Windows environment...'
    # Suppress only Wine's first-run Mono offer. Do not disable mscoree for
    # StreamFab or later Wine processes; Mono can still be installed if needed.
    WINEDLLOVERRIDES="${WINEDLLOVERRIDES:+$WINEDLLOVERRIDES;}mscoree=d" wineboot -i &
    wait "$!" || idle 'Wine initialization failed; inspect container logs.'
    wait_for_windows
fi

if [ -n "$x11_graphics" ]; then
    wine reg add 'HKCU\Software\Wine\X11 Driver' /v ClientSideGraphics \
        /t REG_SZ /d "$x11_graphics" /f ||
        idle 'Could not configure the Wine drawing path; inspect container logs.'
fi

# Select D:\Downloads and E:\StreamFab in StreamFab's storage settings.
/usr/local/bin/streamfab-map-storage

app_path=$(find_app || true)
if [ -n "$app_path" ] && [ -f "$WINEPREFIX/.streamfab-compat/storage-setup-pending" ]; then
    python3 /opt/streamfab/postinstall-restart.py --storage-warning "$$" &
fi
if [ -z "$app_path" ]; then
    # Setup is first-install work even when the optional RAM patch or automatic
    # Docker restart is disabled. A unique boot session prevents stale success.
    STREAMFAB_SETUP_SESSION=$(mktemp -d /tmp/streamfab-setup.XXXXXXXX) || idle 'Could not prepare first-install setup.'
    export STREAMFAB_SETUP_SESSION
    mkdir -p "$WINEPREFIX/.streamfab-compat"
    if [ ! -e "$WINEPREFIX/.streamfab-compat/storage-setup-pending" ] &&
       [ ! -L "$WINEPREFIX/.streamfab-compat/storage-setup-pending" ]; then
        ( set -C; : > "$WINEPREFIX/.streamfab-compat/storage-setup-pending" ) || idle 'Could not record first-install setup state.'
    fi
    if [ "${STREAMFAB_POSTINSTALL_RESTART:-}" = true ] &&
       [ "${STREAMFAB_MEMORY_DEFERRED:-}" = 1 ]; then
        python3 /opt/streamfab/postinstall-restart.py --pending "$$" &
    fi
    installer=${STREAMFAB_INSTALLER:-/installers/streamfab_x64_7060.exe}
    if [ "${STREAMFAB_ONLINE_INSTALLER:-0}" = 1 ]; then
        # Always refetch for an uninstalled prefix, even when the image or a
        # previous failed attempt contains an older bootstrap. Never fall back.
        installer=/config/installers/streamfab_online.exe
        /usr/local/bin/streamfab-fetch-installer "$installer" || \
            idle 'Online installer download failed; check Internet access and restart to retry.'
    fi
    [ -f "$installer" ] || idle "Installer not found: $installer"
    echo 'Opening the StreamFab installer in the browser desktop.'
    echo 'Use the default installation folder; complete installation in the browser.'
    restart_watcher=
    if [ "${STREAMFAB_POSTINSTALL_RESTART:-}" = true ] &&
       [ "${STREAMFAB_MEMORY_DEFERRED:-}" = 1 ]; then
        python3 /opt/streamfab/postinstall-restart.py "$$" &
        restart_watcher=$!
    fi
    launch_windows "$installer" &
    installer_pid=$!
    python3 /opt/streamfab/storage-setup-firstboot.py "$$" &
    setup_worker=$!
    wait "$installer_pid" || true
    if [ "$postinstall_restart" -eq 0 ]; then
        wait_for_windows || true
    fi
    if kill -0 "$setup_worker" 2>/dev/null; then
        : > "$STREAMFAB_SETUP_SESSION/cancel" || true
        kill "$setup_worker" 2>/dev/null || true
        wait "$setup_worker" 2>/dev/null || true
    fi
    if [ -n "$restart_watcher" ]; then
        kill "$restart_watcher" 2>/dev/null || true
        wait "$restart_watcher" 2>/dev/null || true
    fi
    if [ "$postinstall_restart" -eq 1 ]; then
        echo 'Post-install restart requested; asking Wine to close its session.'
        if python3 /opt/streamfab/postinstall-restart.py --cleanup; then
            echo 'Post-install handoff complete; requesting one Docker restart.'
            exit 75
        fi
        echo 'StreamFab shutdown failed; restart canceled. Check container logs.' >&2
        idle 'Restart manually after closing applications.'
    fi
    app_path=$(find_app || true)
    [ -n "$app_path" ] || idle 'StreamFab was not found after the installer closed.'
fi

# Only the downloaded online bootstrap is disposable. Do this on the next
# startup, after the old container has stopped and the installation is present.
if [ "${STREAMFAB_ONLINE_INSTALLER:-0}" = 1 ] &&
   [ -f "$WINEPREFIX/.streamfab-compat/postinstall-restart-requested" ] &&
   [ -f /config/installers/streamfab_online.exe ]; then
    if rm -f /config/installers/streamfab_online.exe; then
        echo 'Removed the downloaded StreamFab setup bootstrap.'
    else
        echo 'Could not remove the downloaded StreamFab setup bootstrap.' >&2
    fi
fi

cd "$(dirname "$app_path")"
if [ -x /usr/local/bin/streamfab-updater-compat ]; then
    /usr/local/bin/streamfab-updater-compat "$(dirname "$app_path")" ||
        idle 'Updater compatibility preparation failed; inspect container logs.'
fi
if [ "${STREAMFAB_REFRESH_CA:-0}" = 1 ]; then
    /usr/local/bin/streamfab-refresh-ca "$(dirname "$app_path")"
fi
echo "Starting $app_path"
if [ "${STREAMFAB_RECOVERY_CONTROLS:-1}" = 1 ] &&
   [ "${STREAMFAB_VIRTUAL_DESKTOP:-1}" = 1 ] &&
   [ -f /opt/streamfab/StreamFabControl.exe ]; then
    # A resident helper preserves the desktop after Exit and guards updater handoffs.
    launch_windows /opt/streamfab/StreamFabControl.exe --daemon --app "$(winepath -w "$app_path")" &
    wait "$!" || echo 'Recovery controller exited; inspect container logs.'
    wait_for_windows
    idle 'The recovery controller and all Windows processes have exited.'
fi
set -- "$app_path"
if [ "${STREAMFAB_SOFTWARE_RENDERING:-1}" = 1 ]; then
    set -- "$@" --disable-gpu --disable-gpu-compositing --disable-direct-composition
fi
if [ "${STREAMFAB_DISABLE_D3D11_WARP:-0}" = 1 ]; then
    set -- "$@" --disable-gpu-rasterization --disable-d3d11-warp
fi
launch_windows "$@" &
wait "$!" || echo 'StreamFab launcher returned an error; waiting for remaining Windows processes.'
wait_for_windows
idle 'All Windows processes have exited.'
