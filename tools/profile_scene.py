#!/usr/bin/env python3
"""Where our port spends its time in a benchmark scene: reaches it at 4x speed, then profiles at normal speed.

Usage: tools/profile_scene.py GM4P01 race --card CARD [--seconds 8] [--out FILE]

The scene is a "measure NAME" of tests/routes/<ID>/bench.txt. Prints the instructions per frame (which repeat well,
unlike CPU time) and the functions where the samples land, from macOS's `sample`.
"""

import argparse
import ctypes
import re
import subprocess
import tempfile
import time
from pathlib import Path

import bench_dolphin as bench


def thread_counts(pid):
    """Instructions and cycles so far of each thread (libproc's PROC_PIDTHREADCOUNTS, one record per kind of core)."""
    ids, counts = (ctypes.c_uint64 * 512)(), {}
    for tid in ids[:bench.LIBC.proc_pidinfo(pid, 28, ctypes.c_uint64(0), ids, ctypes.sizeof(ids)) // 8]:
        c, info = (ctypes.c_uint64 * 11)(), (ctypes.c_char * 112)()
        if bench.LIBC.proc_pidinfo(pid, 34, ctypes.c_uint64(tid), c, ctypes.sizeof(c)) > 0:
            bench.LIBC.proc_pidinfo(pid, 15, ctypes.c_uint64(tid), info, ctypes.sizeof(info))
            name = info.raw[48:].split(b"\0")[0].decode(errors="replace")
            counts[tid] = (name or f"thread {tid}", c[1] + c[6], c[2] + c[7])
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game")
    parser.add_argument("scene")
    parser.add_argument("--card", type=Path, required=True)
    parser.add_argument("--seconds", type=int, default=8)
    parser.add_argument("--unlimited", action="store_true", help="no speed limit: runs on the fast cores, so cycles compare")
    parser.add_argument("--no-sample", action="store_true", help="counters only")
    parser.add_argument("--out", type=Path, help="keep the full call tree")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        side = bench.Ours(args.game, Path(tmp), args.card, None)
        try:
            side.command(["speed", "4"])
            for line in (bench.ROOT / "tests" / "routes" / args.game / "bench.txt").read_text().splitlines():
                words = line.split("#")[0].split()
                if words[:1] == ["measure"]:
                    if words[1] == args.scene:
                        break
                    side.command(["wait", str(int(float(words[2]) * 60))])
                elif words and words[0] not in ("unlimited", "capture"):
                    side.command(words)
            side.wait_ready()
            side.command(["speed", "60" if args.unlimited else "1"])
            time.sleep(2)
            before, threads = bench.counters(side.proc.pid), thread_counts(side.proc.pid)
            time.sleep(args.seconds)
            after, threads_after = bench.counters(side.proc.pid), thread_counts(side.proc.pid)
            shots = bench.ROOT / "build" / "profile"  # look at them: a missed press measures a menu
            shots.mkdir(parents=True, exist_ok=True)
            side.capture(args.scene, shots / args.game)
            tree = args.out or Path(tmp) / "sample.txt"
            if not args.no_sample:
                subprocess.run(["sample", str(side.proc.pid), str(args.seconds), "1", "-file", str(tree)],
                               capture_output=True)
        finally:
            side.stop()
        frames = len(side.frame_times(before["t"], after["t"]))
        print(f"{(after['instructions'] - before['instructions']) / frames / 1e6:.1f} M instructions/frame, "
              f"{(after['cycles'] - before['cycles']) / frames / 1e6:.1f} M cycles/frame, "
              f"{1000 * (after['cpu'] - before['cpu']) / frames:.2f} ms CPU/frame")
        per_thread = [(i - threads.get(t, (0, 0, 0))[1], c - threads.get(t, (0, 0, 0))[2], name)
                      for t, (name, i, c) in threads_after.items()]
        for i, c, name in sorted(per_thread, reverse=True)[:6]:
            print(f"  {i / frames / 1e6:6.2f} M instructions, {c / frames / 1e6:6.2f} M cycles  {name}")
        print(getattr(side, "last_frame", ""))
        if args.no_sample:
            return
        top = tree.read_text().split("Sort by top of stack")[1].split("Binary Images")[0]
        for line in top.splitlines()[1:60]:
            if not re.search(r"__psynch|semaphore_wait|mach_msg|kevent|__semwait|workq_kernreturn|__ulock_wait", line):
                print(line)


if __name__ == "__main__":
    main()
