#!/usr/bin/env python3
"""How much a game looks like the original: plays a route in our port and in Dolphin at once, compares screenshots.

Usage: tools/compare_images.py GM4P01 [--scenario route.txt] [--card CARD] [--out DIR] [--again] [--save]

The route (default: tests/routes/<ID>/images.txt, or bench.txt without one) is a benchmark scenario
(tools/bench_dolphin.py: wait, press, stick) with `capture NAME` lines; without a card, both start from the same new one. Both sides load at their own pace, so
capture screens that wait for the player. What is animated there is never at the same instant on both sides: each side
takes a few pictures, and pixels that change from one to the next are left out. The score is the share of the others
that look the same: at most 16 apart, of 255, on every channel, once both are cropped to the game's image and laid over
each other, in the same colours and at the original resolution. Writes DIR/NAME.png (ours, Dolphin, difference x4, animated parts in blue): look
at it before trusting a score. --save records the scores in docs/games.json. Needs ffmpeg and numpy.
"""

import argparse
import itertools
import re
import shutil
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench_dolphin import Dolphin, Ours  # noqa: E402
from games import ROOT, keep_display_on, paths, save_result  # noqa: E402

SRGB = "/System/Library/ColorSync/Profiles/sRGB Profile.icc"
SIDES = {"ours": 64, "dolphin": 56}  # height of the title bar
PICTURES = 4
TOLERANCE = 16  # between the two sides, of 255
MOVES = 4  # within one side
FFMPEG = ["ffmpeg", "-loglevel", "error", "-y"]


def play(cls, name, args, work, card, shots):
    class Burst(cls):
        def capture(self, scene, out):
            for i in range(PICTURES):
                super().capture(f"{scene}.{i}", out)

    side = Burst(args.game, work, card, False)
    try:
        side.play(args.scenario, shots / name)
    finally:
        side.stop()


def frame(side, shots):
    """Where the game's picture is in this side's screenshots: without the title bar nor the black borders."""
    listing = shots / f"{side}.txt"
    files = sorted(shots.glob(f"{side}-*.png"))
    listing.write_text("".join(f"file '{f.name}'\n" for f in files))
    log = subprocess.run(["ffmpeg", "-y", "-f", "concat", "-i", listing, "-vf",
                          f"crop=iw:ih-{SIDES[side]}:0:{SIDES[side]},cropdetect=limit=24:round=2:skip=0:reset=0", "-f", "null", "-"],
                         check=True, capture_output=True, text=True).stderr
    w, h, x, y = map(int, re.findall(r"crop=(\d+):(\d+):(\d+):(\d+)", log)[-1])
    return x, y + SIDES[side], x + w, y + SIDES[side] + h


def cropped(edges):
    left, top, right, bottom = edges
    return f"crop={right - left}:{bottom - top}:{left}:{top}:exact=1,scale=640:480:flags=area"


def align(moved, frames, captures, shots, pool):
    """Moves the edges of one side's frame until both pictures overlap best: dark borders are only seen to within a few
    pixels. Returns what still differs, and the frames."""
    def pictures(side, edges):
        return list(pool.map(lambda scene: read(shots / f"{side}-{scene}.0.png", cropped(edges)), captures))

    def distance(edges):
        try:
            return sum(np.abs(a - b).mean() for a, b in zip(pictures(moved, edges), target))
        except subprocess.CalledProcessError:  # out of the screenshot
            return np.inf

    target, best = next(pictures(side, frames[side]) for side in SIDES if side != moved), frames[moved]
    lowest = distance(best)
    for step in (16, 8, 4, 2, 1):
        for edges, way in itertools.product(({0, 2}, {1, 3}, {0}, {1}, {2}, {3}), (-step, step)):  # whole picture, then each edge
            tried = [v + way * (i in edges) for i, v in enumerate(best)]
            if (d := distance(tried)) < lowest:
                best, lowest = tried, d
    return lowest, {**frames, moved: best}


def read(shot, crop):
    raw = subprocess.run([*FFMPEG, "-i", shot, "-vf", crop, "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(480, 640, 3).astype(np.int16)


def compare(scene, frames, shots, out):
    """The match, and the share of the screen it was judged on, both in %."""
    ours, dolphin = ([read(shots / f"{side}-{scene}.{i}.png", crop) for i in range(PICTURES)] for side, crop in zip(SIDES, frames))
    moving = np.any([np.ptp(side, axis=0).max(axis=2) > MOVES for side in (ours, dolphin)], axis=0)
    a, b = min(itertools.product(ours, dolphin), key=lambda pair: np.abs(pair[0] - pair[1])[~moving].sum())
    difference = np.abs(a - b)
    same = difference.max(axis=2) <= TOLERANCE
    shown = np.where(moving[..., None], (0, 0, 90), np.minimum(difference * 4, 255))
    subprocess.run([*FFMPEG, "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "1920x480", "-i", "-", out / f"{scene}.png"], check=True,
                   input=np.hstack([a, b, shown]).astype(np.uint8).tobytes())
    return {"match": round(100 * float(same[~moving].mean()), 1), "still": round(100 * float((~moving).mean()), 1)}


def record(args, shots):
    """Plays the scenario on both sides at once and leaves their screenshots in `shots`."""
    shutil.rmtree(shots, ignore_errors=True)
    shots.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        card = args.card or work / "new.raw"
        if not args.card:  # our port formats the cards it creates
            iso, dol, runtime, _ = paths(args.game)
            subprocess.run([runtime / "ppcrun_native", dol, "--disc", iso, "--memcard", card, "--max-mmio", "1"],
                           capture_output=True)
        sides = [threading.Thread(target=play, args=(cls, name, args, work, card, shots))
                 for name, cls in (("ours", Ours), ("dolphin", Dolphin))]
        for s in sides:
            s.start()
        for s in sides:
            s.join()
    for shot in shots.glob("*.png"):  # screenshots carry the display's colour profile
        # Our window is converted from sRGB to the display; Dolphin's colours reach it as they are.
        how = "--embedProfile" if shot.name.startswith("dolphin") else "--matchTo"
        subprocess.run(["sips", how, SRGB, shot, "--out", shot], check=True, capture_output=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game")
    parser.add_argument("--scenario", type=Path)
    parser.add_argument("--card", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--again", action="store_true", help="score the last screenshots again, without playing")
    parser.add_argument("--save", action="store_true")
    args = parser.parse_args()
    routes = ROOT / "tests" / "routes" / args.game
    args.scenario = args.scenario or next(p for p in (routes / "images.txt", routes / "bench.txt") if p.exists())
    out = args.out or ROOT / "build" / "compare" / args.game
    shots = out / "shots"
    if not args.again:
        keep_display_on()
        record(args, shots)
    captures = re.findall(r"^capture (\S+)", args.scenario.read_text(), re.M)
    frames = {side: frame(side, shots) for side in SIDES}
    with ThreadPoolExecutor(6) as pool:
        _, frames = min((align(side, frames, captures, shots, pool) for side in SIDES), key=lambda found: found[0])
        frames = [cropped(frames[side]) for side in SIDES]
        scores = dict(zip(captures, pool.map(lambda scene: compare(scene, frames, shots, out), captures)))
    for name, score in scores.items():
        print(f"{name}: {score['match']} % the same, on the {score['still']} % of the screen that is still, {out / (name + '.png')}")
    if args.save:
        save_result(args.game, "image", scores)


if __name__ == "__main__":
    main()
