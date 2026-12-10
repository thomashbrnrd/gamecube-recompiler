#!/bin/sh
# Assembles ppcrecomp.app from a built ppcrun_native (macOS): Info.plist, icon, ad hoc signature.
# Usage: tools/make_app.sh <path to ppcrun_native> <output directory>
# The app plays the disc it was translated from. Homebrew libraries (SDL3, fmt, zstd, abseil) are copied into
# Contents/Frameworks (tools/bundle_libs.py), so Homebrew is not needed to run it.
set -e
binary=${1:?usage: make_app.sh ppcrun_native outdir}
out=${2:?usage: make_app.sh ppcrun_native outdir}
tools=$(cd "$(dirname "$0")" && pwd)
app="$out/ppcrecomp.app"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$binary" "$app/Contents/MacOS/ppcrecomp"

swift "$tools/make_icon.swift" "$work/icon.png"
mkdir "$work/AppIcon.iconset"
for s in 16 32 128 256 512; do
  sips -z $s $s "$work/icon.png" --out "$work/AppIcon.iconset/icon_${s}x${s}.png" >/dev/null
  sips -z $((s * 2)) $((s * 2)) "$work/icon.png" --out "$work/AppIcon.iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$work/AppIcon.iconset" -o "$app/Contents/Resources/AppIcon.icns"

cat > "$app/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>ppcrecomp</string>
  <key>CFBundleDisplayName</key><string>ppcrecomp</string>
  <key>CFBundleIdentifier</key><string>local.ppcrecomp</string>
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
EOF

python3 "$tools/bundle_libs.py" "$app"
codesign --force --sign - "$app" >/dev/null
echo "$app"
