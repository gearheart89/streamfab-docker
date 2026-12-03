#!/bin/sh
set -eu

prefix=${WINEPREFIX:-/config/wine}
mkdir -p "$prefix/dosdevices"

map_drive() {
    letter=$1
    target=$2
    link="$prefix/dosdevices/$letter:"
    if [ ! -d "$target" ] || [ ! -w "$target" ]; then
        echo "Mount a writable host directory at $target before starting StreamFab." >&2
        exit 1
    fi
    if [ -e "$link" ] || [ -L "$link" ]; then
        if [ ! -L "$link" ] || [ "$(readlink "$link")" != "$target" ]; then
            echo "Drive $letter: already exists and does not point to $target; refusing to overwrite it." >&2
            exit 1
        fi
    else
        ln -s "$target" "$link"
    fi
}

map_drive d /output
map_drive e /temp

# Use subfolders in StreamFab's folder picker rather than selecting a drive root.
mkdir -p /output/Downloads /temp/StreamFab
