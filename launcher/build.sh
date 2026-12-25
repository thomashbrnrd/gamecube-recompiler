#!/bin/sh
# Builds the launcher for macOS: build/launcher/Mako.app. Needs Xcode's command line tools and Homebrew's cmake, ninja, zstd and sdl3;
# with VCPKG_ROOT, the two libraries come from vcpkg instead, built for every macOS that Mako supports.
set -e
cd "$(dirname "$0")"
root=$(cd .. && pwd)
out=$root/build/launcher
app=$out/Mako.app
version=${MAKO_VERSION:-0.0.0-dev}
if [ -n "$VCPKG_ROOT" ]; then
  libraries="-DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=arm64-osx -DVCPKG_OVERLAY_TRIPLETS=$PWD/triplets"
  licenses=$out/cmake/vcpkg_installed/arm64-osx/share
  sdl_license=$licenses/sdl3/copyright zstd_license=$licenses/zstd/copyright
else
  sdl=$(brew --prefix sdl3)
  libraries=-DCMAKE_PREFIX_PATH=$(brew --prefix)
  sdl_license=$sdl/LICENSE.txt zstd_license=$(brew --prefix zstd)/LICENSE
fi
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"

cmake -S . -B "$out/cmake" -G Ninja -DCMAKE_BUILD_TYPE=Release -DMAKO_VERSION="$version" $libraries >&2
cmake --build "$out/cmake" >&2
cp "$out/cmake/Mako" "$app/Contents/MacOS/Mako"
rm -rf "$app/Contents/Resources/web" "$app/Contents/Frameworks"
cp -R web "$app/Contents/Resources/"
mkdir -p "$app/Contents/Resources/Licenses"
cp "$sdl_license" "$app/Contents/Resources/Licenses/SDL3.txt"
cp "$zstd_license" "$app/Contents/Resources/Licenses/zstd.txt"
if [ -n "$sdl" ]; then
  mkdir "$app/Contents/Frameworks"
  cp "$sdl/lib/libSDL3.0.dylib" "$app/Contents/Frameworks/"
  install_name_tool -change "$sdl/lib/libSDL3.0.dylib" @rpath/libSDL3.0.dylib "$app/Contents/MacOS/Mako"
  install_name_tool -id @rpath/libSDL3.0.dylib "$app/Contents/Frameworks/libSDL3.0.dylib" 2>/dev/null
  codesign --force --sign - "$app/Contents/Frameworks/libSDL3.0.dylib"
fi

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
  <key>CFBundleShortVersionString</key><string>${version%%-*}</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>LSMinimumSystemVersion</key><string>15.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST
codesign --force --sign - "$app"
echo "$app"
