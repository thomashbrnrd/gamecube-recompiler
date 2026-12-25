#!/bin/sh
# Builds the disk image to give to players: build/launcher/Mako-<version>-beta.dmg.
set -e
cd "$(dirname "$0")"
app=$(./build.sh | tail -1)
version=$(plutil -extract CFBundleShortVersionString raw "$app/Contents/Info.plist")
image=$(dirname "$app")/Mako-$version-beta.dmg
folder=$(mktemp -d)
ditto "$app" "$folder/Mako.app"
ln -s /Applications "$folder/Applications"
cp release.md "$folder/Read Me First.txt"
hdiutil create -quiet -ov -volname "Mako $version beta" -srcfolder "$folder" -format UDZO "$image"
rm -r "$folder"
echo "$image"
