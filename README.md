# StreamFab in Docker

Run the Windows version of StreamFab under Wine on a Linux/amd64 Docker host, with a browser-accessible desktop. StreamFab is installed from the vendor's online installer on first start and continues to manage its own application updates. A StreamFab license and access to the services you use may be required.

This is an experimental community project. Components have been tested with Wine 11.23 on Docker Desktop and Unraid; the combined first-install setup still needs an end-to-end Unraid test. A completed download and an in-app update were tested in isolated environments, but service compatibility can change.

## Unraid

Use the included `unraid/streamfab.xml` template with the image `ghcr.io/gearheart89/streamfab:latest`. Map `/config` to persistent appdata, `/temp` to a cache-pool directory if available, and `/output` to the desired share. Open the WebUI and complete the StreamFab installer. The first-install setup attempts to select `D:\Downloads` for downloads and `E:\StreamFab` for temporary files, and disables opening the folder after each download. These are subfolders **inside** the host directories mounted at `/output` and `/temp`; StreamFab's picker may not accept the drive roots. StreamFab can create additional source-specific subfolders inside the selected download directory. Internet access is required for installation and application updates.

During automatic setup, the notice shows progress while VNC keyboard and mouse input are temporarily disabled. Input is restored when setup ends. The flow checks the saved settings and leaves previously customized paths alone. If the folder selection cannot be verified, set a folder inside `D:\` for downloads and one inside `E:\` for temporary files in StreamFab's settings. The current automatic choices are fixed to the subfolders above; changing the host mount in the template does not by itself change those inner folder names.

The input gate applies to VNC clients. If `XVNC_SERVER_CUSTOM_PARAMS` is overridden, its `-AllowOverride` list must include both `AcceptKeyEvents` and `AcceptPointerEvents`; otherwise automatic setup stops without changing the folders. Other local X clients are outside this gate.

Keep `/config` across image updates. Before permanently deleting an authorized instance or its Wine prefix, deauthorize it in StreamFab. Do not use the same prefix concurrently in two containers.

The Unraid icon is derived from the [StreamFab logo](https://commons.wikimedia.org/wiki/File:StreamFab_logo.svg), credited to StreamFab and licensed under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). Its embedded PNG was extracted and its white background made transparent. See [icon attribution](unraid/ICON-ATTRIBUTION.md); retain this credit and license information while using the icon. This community project is not endorsed by StreamFab.

## Experimental fixes

The template places five options labeled `Experimental fixes` together under **Show more settings**, with `true` selected initially. Only the exact value `true` enables each fix; an unset variable or any other value selects the ordinary behavior.

- `STREAMFAB_X11_FLUSH`: helps repair incomplete or stale window drawing.
- `STREAMFAB_NESTED_COMPOSITOR`: composes window shadows inside the Wine desktop and follows Wine's window order. If its ordering helper fails, the normal desktop is restored.
- `STREAMFAB_TEMP_FILE_FIX`: selects patched 32- and 64-bit Wine 11.23 temporary-file DLLs before Wine starts; otherwise the original Wine DLLs are selected.
- `STREAMFAB_UPDATER_MAP_FIX`: fixes a known race in one identified StreamFab updater build. Unknown versions are untouched. Disabling the option restores the verified original if its backup is present.
- `STREAMFAB_RAM_PATCH`: experimentally reduces browser memory usage using a validated cache for compatible `libcef.dll` layouts. Unsupported layouts fall back to the normal Wine loader and show a notice. The first installation can require a restart to prepare the cache.

The memory optimization is prepared at container startup. If a warning appears, it stays until dismissed; after resolving the reported condition, restart the container to retry. A fresh installation does not show a warning merely because the browser files have not been installed yet. The Unraid template defaults to its `nobody:users` IDs (99:100); choose IDs matching your writable storage if your setup differs.

On a fresh installation, the template requests one Docker restart after folder setup completes and its saved settings verify, so startup preparation and desktop controls can run. The restart is independent of the optional RAM fix, which is checked separately at startup. A 30-second notice permits cancellation and warns that unsaved work may be lost; after requesting a normal session exit, remaining StreamFab application and browser processes are terminated if necessary. An installation-only process signature and a persistent one-time marker limit when this occurs. Update activity, unverified setup, cancellation, or a failure to stop the identified processes prevents the automatic restart. After ten minutes without a restart, a notice explains how to finish setup. Only the downloaded online bootstrap is removed on the next startup. The template sets Docker's `on-failure:1` policy; a manually launched container needs both `STREAMFAB_POSTINSTALL_RESTART=true` and a suitable restart policy to use this feature.

The Wine DLL patch's source and build information are in `rootfs/wine-11.23`; the nested compositor's upstream license is in `rootfs/nested-compositor/LICENSE`. The RAM optimization is included in this project but has not been submitted to Wine.

## Build locally

```sh
docker build -f Dockerfile -t streamfab-local:wine .
docker build -f Dockerfile.wine1123 -t streamfab-local:wine1123 .
docker build -f Dockerfile.online --build-arg STREAMFAB_RUNTIME_IMAGE=streamfab-local:wine1123 -t streamfab-local:online .
```

The image contains no StreamFab installer. An empty prefix fetches the current bootstrap from `STREAMFAB_INSTALLER_URL`, defaulting to the vendor URL in `rootfs/fetch-installer.sh`. Existing installations use the application's own updater. See `.env.example` for Compose settings.

The release workflow stores BuildKit caches as separate `buildcache-*` tags in GHCR. Each Git ref has separate base and Wine caches; release image tags remain separate. The workflow builds the `wine-dependencies` target before adding frequently changed application scripts, so script edits can reuse the Wine package layers. A missing cache triggers a normal rebuild. Cache tags contain intermediate build layers: never put credentials, private data, or downloaded account material in the build context. Changing a cache tag does not delete versioned release images.

The browser desktop offers Start / Show and Recover Windows controls and a docked Wine tray. The container must be restarted to change environment variables; preserve its `/config` volume and authorization.

The promotion guard checks for StreamFab-owned modal dialogs every three seconds and scans each detected dialog once while it stays open. It only requests closure when the dialog includes promotional wording, an installation offer and a non-install close action; unrecognized or unreadable dialogs remain open. Set `STREAMFAB_AUTO_CLOSE_PROMOTIONS=false` to disable this guard. This conservative rule cannot recognize every promotion.
