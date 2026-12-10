#!/bin/sh
# Captures the game window (ppcrun_native --render) to a PNG, without the rest of the screen.
# Usage: tools/capture_window.sh out.png   (needs the Screen Recording permission for the calling app)
set -e
out=${1:?usage: capture_window.sh out.png}
id=$(swift -e '
import CoreGraphics
let list = CGWindowListCopyWindowInfo([.optionAll], kCGNullWindowID) as! [[String: Any]]
for w in list where ["ppcrun_native", "ppcrecomp"].contains(w[kCGWindowOwnerName as String] as? String ?? "") {
  if let n = w[kCGWindowNumber as String] as? Int, let b = w[kCGWindowBounds as String] as? [String: Any],
     (b["Height"] as? Double ?? 0) > 100 { print(n); break }
}')
[ -n "$id" ] || { echo "no game window (ppcrun_native or ppcrecomp)" >&2; exit 1; }
screencapture -x -o -l"$id" "$out"
