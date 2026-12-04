# Linux/amd64 only: StreamFab ships Windows x64 binaries.
ARG GUI_BASE=jlesage/baseimage-gui:ubuntu-24.04-v4@sha256:7d8766b2ecbd03073aff5446186c5304fa86dfe42365af87fbe1224e97945241
FROM ${GUI_BASE} AS wine-dependencies

USER 0:0
RUN dpkg --add-architecture i386 \
    && add-pkg \
        wine wine64 wine32:i386 fonts-liberation fonts-noto-cjk \
        ca-certificates cabextract xterm util-linux \
    && rm -rf /var/lib/apt/lists/* \
    && set-cont-env APP_NAME StreamFab

# Wine's optional OpenGL backend is needed by StreamFab's embedded browser.
RUN add-pkg libgl1 libgl1-mesa-dri libegl1 libegl-mesa0 winbind

ENV WINEPREFIX=/config/wine \
    WINEARCH=win64 \
    WINEDEBUG=-all \
    STREAMFAB_INSTALLER=/installers/streamfab_x64_7060.exe

EXPOSE 5800

# The production WineHQ build consumes wine-dependencies directly. Keep these
# frequently edited scripts out of that base so they do not invalidate WineHQ.
FROM wine-dependencies AS runtime
COPY --chmod=755 rootfs/startapp.sh /startapp.sh
COPY --chmod=755 rootfs/refresh-ca.sh /usr/local/bin/streamfab-refresh-ca
COPY --chmod=755 rootfs/map-storage.sh /usr/local/bin/streamfab-map-storage
