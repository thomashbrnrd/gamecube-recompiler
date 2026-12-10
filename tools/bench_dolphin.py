#!/usr/bin/env python3
"""CPU use of our port against Dolphin on the same disc, with no input.

Usage: tools/bench_dolphin.py GAMEID [--seconds 180] [--from 60] [--only ours|dolphin]

Each side runs alone from launch for --seconds; the CPU time its process spent between --from and the end is
reported as a share of one core (sampled with ps), with its memory at the end. Dolphin runs from a fresh user
profile: Metal, internal resolution x3, no busy-waiting (Dolphin.Core.PrecisionFrameTiming=False; the key must
be written in full, see docs/comparaison.md). Our port runs as the player's app would (--render, settings.ini).
"""

import argparse
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from games import paths  # noqa: E402

DOLPHIN = Path("/Applications/Dolphin.app/Contents/MacOS/Dolphin")


def cpu_seconds(pid):
    """CPU time of a process (user + system), from ps ("[[dd-]hh:]mm:ss.cc")."""
    out = subprocess.run(["ps", "-o", "time=", "-p", str(pid)], capture_output=True, text=True).stdout.strip()
    if not out:
        return None
    days, _, clock = out.rpartition("-")
    parts = [float(p) for p in clock.split(":")]
    seconds = sum(p * 60 ** i for i, p in enumerate(reversed(parts)))
    return seconds + (int(days) * 86400 if days else 0)


def rss_mb(pid):
    out = subprocess.run(["ps", "-o", "rss=", "-p", str(pid)], capture_output=True, text=True).stdout.strip()
    return int(out) / 1024 if out else 0


def measure(name, command, seconds, start):
    with tempfile.TemporaryDirectory() as tmp:
        command = [str(c).replace("{tmp}", tmp) for c in command]
        proc = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            time.sleep(start)
            if proc.poll() is not None:
                sys.exit(f"{name} stopped before the measurement began")
            begin = cpu_seconds(proc.pid)
            time.sleep(seconds - start)
            if proc.poll() is not None:  # closed or crashed: a finished process reports no CPU time
                sys.exit(f"{name} stopped before the end of the measurement (window closed?)")
            end, memory = cpu_seconds(proc.pid), rss_mb(proc.pid)
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()
    if begin is None or end is None:
        sys.exit(f"{name} stopped during the measurement")
    used = end - begin
    print(f"{name:8} {used:6.1f} s of CPU over {seconds - start:.0f} s = {100 * used / (seconds - start):5.1f} % "
          f"of a core, {memory:.0f} MB")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game")
    parser.add_argument("--seconds", type=float, default=180)
    parser.add_argument("--from", dest="start", type=float, default=60)
    parser.add_argument("--only", choices=["ours", "dolphin"])
    args = parser.parse_args()
    iso, dol, runtime, missing = paths(args.game)
    if missing:
        sys.exit(f"missing: {', '.join(map(str, missing))}")
    if args.only != "dolphin":
        measure("ours", [runtime / "ppcrun_native", dol, "--disc", iso, "--render", "--memcard", "{tmp}/card.raw"],
                args.seconds, args.start)
    if args.only != "ours":
        measure("dolphin", [DOLPHIN, "-u", "{tmp}/dolphin", "-b", "-v", "Metal",
                            "-C", "GFX.Settings.InternalResolution=3",
                            "-C", "Dolphin.Core.PrecisionFrameTiming=False", "-e", iso], args.seconds, args.start)


if __name__ == "__main__":
    main()
