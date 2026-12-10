#!/bin/sh
# Builds the app (tools/make_app.sh) and installs it in /Applications/GameCube (Finder, Launchpad, Spotlight).
# Usage: tools/install_app.sh <path to ppcrun_native> <build directory> [disc image]
set -e
app=$("$(dirname "$0")/make_app.sh" "$@")
dest=/Applications/GameCube
mkdir -p "$dest"
rm -rf "$dest/$(basename "$app")"
ditto "$app" "$dest/$(basename "$app")"
echo "$dest/$(basename "$app")"
