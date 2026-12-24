#!/bin/sh
# Captures the game window (ppcrun_native --render) to a PNG, without the rest of the screen.
# Usage: tools/capture_window.sh out.png [pid]   (needs the Screen Recording permission for the calling app)
# Without a pid: the game's own processes; with one: that process's largest window (Dolphin, say).
set -e
out=${1:?usage: capture_window.sh out.png [pid]}
# The game's processes, whatever the app is called (a game's app takes its title).
pids=${2:-$(pgrep -f 'ppcrun_native|MacOS/ppcrecomp' | tr '\n' ',')}
id=$(PIDS="$pids" swift -e '
import CoreGraphics
import Foundation
let pids = Set((ProcessInfo.processInfo.environment["PIDS"] ?? "").split(separator: ",").compactMap { Int($0) })
let list = CGWindowListCopyWindowInfo([.optionAll], kCGNullWindowID) as! [[String: Any]]
// The game window is the largest one (menus and panels are windows too).
var best = (id: 0, area: 0.0)
for w in list where pids.contains(w[kCGWindowOwnerPID as String] as? Int ?? -1) {
  if let n = w[kCGWindowNumber as String] as? Int, let b = w[kCGWindowBounds as String] as? [String: Any] {
    // Hidden windows can be as large as the game window (Dolphin): one on screen or titled like it wins.
    let onscreen = w[kCGWindowIsOnscreen as String] as? Bool ?? false
    let titled = (w[kCGWindowName as String] as? String ?? "").contains(" | ")  // Dolphin names its game window so
    let shown = (titled ? 2e9 : 0) + (onscreen ? 1e9 : 0)
    let area = shown + (b["Width"] as? Double ?? 0) * (b["Height"] as? Double ?? 0)
    if area > best.area { best = (n, area) }
  }
}
if best.id != 0 { print(best.id) }')
[ -n "$id" ] || { echo "no game window (ppcrun_native or ppcrecomp)" >&2; exit 1; }
screencapture -x -o -l"$id" "$out"
