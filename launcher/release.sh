#!/bin/sh
# Builds what is given to players, in build/launcher: Mako-<version>.dmg on macOS, Mako-<version>.zip on Windows.
set -e
cd "$(dirname "$0")"
export MAKO_VERSION="${MAKO_VERSION:-0.0.0-dev}"
if [ "$(uname)" = Darwin ]; then
  app=$(./build.sh | tail -1)
  file=$(dirname "$app")/Mako-$MAKO_VERSION.dmg
  folder=$(mktemp -d)
  ditto "$app" "$folder/Mako.app"
  ln -s /Applications "$folder/Applications"
  cp ../docs/install.md "$folder/Read Me First.txt"
  hdiutil create -quiet -ov -volname "Mako $MAKO_VERSION" -srcfolder "$folder" -format UDZO "$file"
  rm -r "$folder"
else
  out=$(cd .. && pwd)/build/launcher
  file=$out/Mako-$MAKO_VERSION.zip
  cmake -S . -B "$out/cmake" -A x64 -T ClangCL -DMAKO_VERSION="$MAKO_VERSION" -DVCPKG_TARGET_TRIPLET=x64-windows-static \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
  cmake --build "$out/cmake" --config Release --parallel
  rm -rf "$out/Mako" "$file"
  mkdir -p "$out/Mako/Licenses"
  cp -r "$out/cmake/Release/Mako.exe" web "$out/Mako/"
  for name in curl sdl3 webview2-sdk zlib zstd; do cp "$out/cmake/vcpkg_installed/x64-windows-static/share/$name/copyright" "$out/Mako/Licenses/$name.txt"; done
  cp ../docs/install.md "$out/Mako/Read Me First.txt"
  (cd "$out" && 7z a -bso0 "$file" Mako)
fi
echo "$file"
