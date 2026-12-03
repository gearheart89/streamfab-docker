#!/bin/sh
# Fetch only the bootstrap. The vendor installer downloads the actual release.
set -eu
destination=$1
url=${STREAMFAB_INSTALLER_URL:-https://www.dvdfab.cn/mlink/download.php?g=StreamFab_Online}
mkdir -p "$(dirname "$destination")"
partial=$(mktemp "${destination}.partial.XXXXXX")
trap 'rm -f "$partial"' EXIT HUP INT TERM
echo 'Fetching the current StreamFab online installer from the vendor...'
wget --no-verbose --https-only --max-redirect=10 --timeout=60 --tries=3 \
    -O "$partial" "$url"
[ "$(head -c 2 "$partial")" = MZ ] || {
    echo 'The installer response is not a Windows executable.' >&2
    exit 1
}
chmod 644 "$partial"
mv -f "$partial" "$destination"
trap - EXIT HUP INT TERM
sha256sum "$destination" > "${destination}.sha256"
printf '%s\n' "$url" > "${destination}.source-url"
date -u +%Y-%m-%dT%H:%M:%SZ > "${destination}.downloaded-at"
echo 'Fresh online installer downloaded; opening interactive installation.'
