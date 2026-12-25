#!/usr/bin/env python3
"""Plays a scripted route in a game window and captures the screen at chosen points.

Usage: tools/drive.py tests/routes/GM4P01/race-2p.txt [--out DIR] [--keep]

A route is a list of control pipe commands (runtime/control.hpp: press, stick, wait, p2 ..., speed), plus:
  game GAMEID          which game (first line)
  card PATH            memory card, or folder of Wii storage, to start from (copied first; default: a new one)
  replay FILE          controllers recorded by tools/play_session.py, next to the route
  replay-end           wait until the recording is over
  autorace             drive to the finish of the race about to start (tools/autorace.py)
  capture NAME         when the game gets there, save the window as DIR/NAME.png
The game's messages go to DIR/log.txt, the milliseconds between its frames to DIR/frame-times.txt.
Lines starting with # are comments. The game runs 4 times faster unless the route says otherwise; --keep leaves
the window open at the end (to play on). Needs the Screen Recording permission (tools/capture_window.sh).
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from autorace import Race  # noqa: E402
from games import ROOT, keep_display_on, paths  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("route", type=Path)
    parser.add_argument("--out", type=Path, default=Path("build/captures"))
    parser.add_argument("--keep", action="store_true")
    parser.add_argument("--wav", action="store_true", help="also record the sound, as DIR/sound.wav")
    parser.add_argument("--nand", type=Path, help="Wii storage to play on and leave there, instead of a new one")
    args = parser.parse_args()

    lines = [l.strip() for l in args.route.read_text().splitlines()]
    lines = [l for l in lines if l and not l.startswith("#")]
    game = next(l.split()[1] for l in lines if l.startswith("game "))
    iso, dol, runtime, missing = paths(game)
    if missing:
        sys.exit(f"missing: {', '.join(map(str, missing))}")
    args.out.mkdir(parents=True, exist_ok=True)
    keep_display_on()

    replay = [w for l in lines if l.startswith("replay ") for w in ("--replay", args.route.parent / l[7:].strip())]

    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        card = tmp / "card.raw"
        for l in lines:
            if l.startswith("card "):
                source = Path(os.path.expanduser(l[5:].strip()))
                shutil.copytree(source, tmp / "nand") if source.is_dir() else shutil.copy(source, card)
        pipe, log = tmp / "control", args.out / "log.txt"
        os.mkfifo(pipe)
        game_proc = subprocess.Popen(
            [runtime / "ppcrun_native", dol, "--disc", iso, "--render", "--mute", "--speed", "4", "--control", pipe,
             "--frame-times", args.out / "frame-times.txt",
             "--memcard", card, "--nand", args.nand or tmp / "nand", *replay,
             *(["--wav", args.out / "sound.wav"] if args.wav else [])], stdout=subprocess.DEVNULL, stderr=open(log, "w"))
        try:
            with open(os.open(pipe, os.O_RDWR), "w") as control:  # not blocked by a game that never reads it
                for l in lines:
                    if l.startswith(("game ", "card ", "replay ")):
                        continue
                    if l.startswith("capture "):
                        name = l.split(maxsplit=1)[1]
                        control.write(f"mark {name}\n")
                        control.flush()
                        wait_for(log, f"control: mark {name}", game_proc)
                        time.sleep(0.3)  # the frame after the mark reaches the window
                        out = args.out / f"{name}.png"
                        subprocess.run([ROOT / "tools" / "capture_window.sh", out, str(game_proc.pid)], check=True)
                        print(out)
                    elif l == "replay-end":
                        wait_for(log, "replay: end", game_proc)
                    elif l == "autorace":
                        control.write("mark autorace\n")
                        control.flush()
                        wait_for(log, "control: mark autorace", game_proc)
                        Race(game, control, log).run()
                    else:
                        control.write(l + "\n")
                        control.flush()
                if args.keep:
                    control.write("speed 1\n")
                    control.flush()
                    print("playing on; close the window to stop")
                    game_proc.wait()
        finally:
            if game_proc.poll() is None:
                game_proc.terminate()
                try:
                    game_proc.wait(5)
                except subprocess.TimeoutExpired:  # stuck in a loop, it does not see the request
                    game_proc.kill()


def wait_for(log, text, proc, stall=30):
    """Waits for `text` in the log, as long as the game keeps writing to it (it reports every 60 frames)."""
    size, since = 0, time.monotonic()
    while text not in (content := log.read_text(errors="replace")):
        if proc.poll() is not None:
            sys.exit("the game stopped; see " + str(log))
        if len(content) != size:
            size, since = len(content), time.monotonic()
        elif time.monotonic() - since > stall:
            sys.exit(f"timed out waiting for '{text}'")
        time.sleep(0.1)


if __name__ == "__main__":
    main()
