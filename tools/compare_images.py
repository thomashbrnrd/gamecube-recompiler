#!/usr/bin/env python3
"""Same scene, two pictures: plays a route in our port and in Dolphin at once and compares their screenshots.

Usage: tools/compare_images.py GUNP5D --scenario route.txt [--card CARD] [--out DIR]

The route is a benchmark scenario (tools/bench_dolphin.py: wait, press, stick) with `capture NAME` lines; without a
card, both start from the same new one. For each capture, writes DIR/NAME.png (ours, Dolphin, difference x4) and prints
the mean difference per channel (of 255), after the same crop and in the same colour space. Both sides load at their own
pace: capture screens that wait for the player. Around 2 to 5: same picture, edges aside; look at the rest.
"""

import argparse
import re
import shutil
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench_dolphin import Dolphin, Ours  # noqa: E402
from games import ROOT, paths  # noqa: E402

SRGB = "/System/Library/ColorSync/Profiles/sRGB Profile.icc"
# Without the title bar, nor our window's black bars.
CROPS = {"ours": "crop=(ih-56)*4/3:ih-56:(iw-ow)/2:56", "dolphin": "crop=iw:ih-56:0:56"}


def play(cls, name, args, work, card):
    side = cls(args.game, work, card, False)
    try:
        side.play(args.scenario, work / name)
    finally:
        side.stop()


def compare(name, work, out):
    shots = [work / f"{side}-{name}.png" for side in CROPS]
    for shot in shots:  # screenshots carry the display's colour profile
        subprocess.run(["sips", "--matchTo", SRGB, shot, "--out", shot], check=True, capture_output=True)
    crop = "".join(f"[{i}]{c},scale=960:720:flags=area,format=gbrp,split[{s}1][{s}2];" for i, (s, c) in enumerate(CROPS.items()))
    graph = crop + ("[ours1][dolphin1]blend=all_mode=difference,lutrgb=r=val*4:g=val*4:b=val*4[d];"
                    "[ours2][dolphin2][d]hstack=inputs=3")
    ffmpeg = ["ffmpeg", "-loglevel", "error", "-y"]
    subprocess.run([*ffmpeg, "-i", shots[0], "-i", shots[1], "-filter_complex", graph, out / f"{name}.png"], check=True)
    pixels = subprocess.run([*ffmpeg, "-i", out / f"{name}.png", "-vf", "crop=960:720:1920:0", "-f", "rawvideo", "-pix_fmt",
                             "rgb24", "-"], check=True, capture_output=True).stdout
    return sum(pixels) / len(pixels) / 4


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game")
    parser.add_argument("--scenario", type=Path, required=True)
    parser.add_argument("--card", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    out = args.out or ROOT / "build" / "compare" / args.game
    out.mkdir(parents=True, exist_ok=True)
    captures = re.findall(r"^capture (\S+)", args.scenario.read_text(), re.M)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        card = work / "new.raw"
        if args.card:
            shutil.copy(args.card, card)
        else:  # our port formats the cards it creates
            iso, dol, runtime, _ = paths(args.game)
            subprocess.run([runtime / "ppcrun_native", dol, "--disc", iso, "--memcard", card, "--max-mmio", "1"],
                           capture_output=True)
        sides = [threading.Thread(target=play, args=(cls, name, args, work, card))
                 for name, cls in (("ours", Ours), ("dolphin", Dolphin))]
        for s in sides:
            s.start()
        for s in sides:
            s.join()
        for name in captures:
            print(f"{name}: mean difference {compare(name, work, out):.1f}, {out / (name + '.png')}")


if __name__ == "__main__":
    main()
