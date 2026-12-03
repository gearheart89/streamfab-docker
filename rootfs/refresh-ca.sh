#!/bin/sh
set -eu

app_dir=$1
root=/usr/share/ca-certificates/mozilla/SSL.com_TLS_RSA_Root_CA_2022.crt
[ -r "$root" ] || { echo "Required system CA is missing: $root" >&2; exit 1; }
root_body=$(sed '/-----/d' "$root" | tr -d '\r\n')
[ -n "$root_body" ] || exit 1

for name in fabcom.crt fabnew.crt; do
    bundle="$app_dir/$name"
    [ -f "$bundle" ] || continue
    bundle_body=$(sed '/-----/d' "$bundle" | tr -d '\r\n')
    case "$bundle_body" in
        *"$root_body"*) continue ;;
    esac
    # Keep the first vendor bundle; updates can replace the active bundle later.
    if [ ! -e "$bundle.vendor-original" ]; then
        cp -p "$bundle" "$bundle.vendor-original"
    fi
    temp_bundle=$(mktemp "$app_dir/.streamfab-ca.XXXXXX")
    trap 'rm -f "$temp_bundle"' EXIT HUP INT TERM
    cat "$bundle" > "$temp_bundle"
    printf '\n' >> "$temp_bundle"
    cat "$root" >> "$temp_bundle"
    chmod --reference="$bundle" "$temp_bundle"
    mv -f "$temp_bundle" "$bundle"
    trap - EXIT HUP INT TERM
    echo "Added the system-trusted SSL.com CA to $name."
done
