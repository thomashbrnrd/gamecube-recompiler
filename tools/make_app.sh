#!/bin/sh
# Assembles a macOS app from a built ppcrun_native: Info.plist, icon, ad hoc signature.
# Usage: tools/make_app.sh <path to ppcrun_native> <output directory> [disc image]
# With the disc (the player's own, which the build was translated from), the app takes the game's title and an
# icon drawn from its banner, and remembers the disc; without it, it is "ppcrecomp" and asks for the disc.
# Homebrew libraries (SDL3, fmt, zstd, abseil) are copied into Contents/Frameworks (tools/bundle_libs.py), so
# Homebrew is not needed to run it. Prints the app's path.
set -e
binary=${1:?usage: make_app.sh ppcrun_native outdir [disc]}
out=${2:?usage: make_app.sh ppcrun_native outdir [disc]}
disc=$3
tools=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

name=ppcrecomp
id=ppcrecomp
if [ -n "$disc" ]; then
  info=$("$binary" --disc "$disc" --export-icon "$work/icon.png")
  id=$(printf '%s' "$info" | cut -f1)
  title=$(printf '%s' "$info" | cut -f2-)
  name=$(printf '%s' "$title" | sed 's/: / - /g; s/[:\/]/-/g')  # Finder shows ":" as "/"
else
  swift "$tools/make_icon.swift" "$work/icon.png"
  title=ppcrecomp
fi
app="$out/$name.app"

rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$binary" "$app/Contents/MacOS/ppcrecomp"
[ -n "$disc" ] && (cd "$(dirname "$disc")" && printf '%s\n' "$PWD/$(basename "$disc")") > "$app/Contents/Resources/disc.txt"

mkdir "$work/AppIcon.iconset"
for s in 16 32 128 256 512; do
  sips -z $s $s "$work/icon.png" --out "$work/AppIcon.iconset/icon_${s}x${s}.png" >/dev/null
  sips -z $((s * 2)) $((s * 2)) "$work/icon.png" --out "$work/AppIcon.iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$work/AppIcon.iconset" -o "$app/Contents/Resources/AppIcon.icns"

xml_title=$(printf '%s' "$title" | sed 's/&/\&amp;/g; s/</\&lt;/g; s/>/\&gt;/g')
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>$xml_title</string>
  <key>CFBundleDisplayName</key><string>$xml_title</string>
  <key>CFBundleIdentifier</key><string>local.ppcrecomp.$id</string>
  <key>CFBundleExecutable</key><string>ppcrecomp</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.1</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST

python3 "$tools/bundle_libs.py" "$app" >&2
codesign --force --sign - "$app" >/dev/null
echo "$app"
