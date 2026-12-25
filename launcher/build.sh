#!/bin/sh
# Builds the launcher: build/launcher/Mako.app. Needs Xcode's command line tools and Homebrew's zstd.
set -e
cd "$(dirname "$0")"
root=$(cd .. && pwd)
out=$root/build/launcher
app=$out/Mako.app
zstd=$(brew --prefix zstd)
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"

for source in disc.cpp ../recomp/src/disc.cpp ../runtime/banner.cpp; do
  object=$out/$(echo "$source" | tr '/.' '__').o
  clang++ -std=c++20 -O2 -mmacosx-version-min=15.0 -I. -I../recomp/src -I../runtime -I../ppc -I"$zstd/include" -c "$source" -o "$object"
  set -- "$@" "$object"
done
swiftc -O -swift-version 5 -parse-as-library -target arm64-apple-macosx15.0 -import-objc-header disc.h \
  App.swift MenuView.swift Library.swift Artwork.swift Player.swift Gamepad.swift "$@" "$zstd/lib/libzstd.a" -lc++ -Xlinker -w -o "$app/Contents/MacOS/Mako"

if [ ! -f "$app/Contents/Resources/Mako.icns" ]; then
  set="$out/Mako.iconset"
  mkdir -p "$set"
  swift icon.swift "$out/icon.png"
  for s in 16 32 128 256 512; do
    sips -z $s $s "$out/icon.png" --out "$set/icon_${s}x${s}.png" >/dev/null
    sips -z $((s * 2)) $((s * 2)) "$out/icon.png" --out "$set/icon_${s}x${s}@2x.png" >/dev/null
  done
  iconutil -c icns "$set" -o "$app/Contents/Resources/Mako.icns"
fi
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Mako</string>
  <key>CFBundleIdentifier</key><string>local.mako.launcher</string>
  <key>CFBundleExecutable</key><string>Mako</string>
  <key>CFBundleIconFile</key><string>Mako</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.1</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>LSMinimumSystemVersion</key><string>15.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST
codesign --force --sign - "$app"
echo "$app"
