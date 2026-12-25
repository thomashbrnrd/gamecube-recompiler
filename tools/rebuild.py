#!/usr/bin/env python3
"""Translates games again and rebuilds them, after a change to the recompiler.

    python3 tools/rebuild.py [ID …]     # every game with a build by default
"""
import subprocess
import sys
import time

from games import GAMES, ROOT, paths


def rebuild(game):
    iso, dol, runtime, _ = paths(game)
    build = runtime.parent
    cache = (build / "CMakeCache.txt").read_text().splitlines()
    gen = next(line.split("=", 1)[1] for line in cache if line.startswith("PPC_GEN_DIR"))
    modules = [arg for m in GAMES.get(game, {}).get("modules", []) for arg in ("--module", m)]
    subprocess.run([ROOT / "build/cmake/recomp/ppcrecomp", "emit", iso if modules else dol, gen, *modules], check=True,
                   stdout=subprocess.DEVNULL)
    subprocess.run(["cmake", "--build", build, "--target", "ppcrun", "ppcrun_native"], check=True, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    known = [*GAMES, *(d.name for d in (ROOT / "build/games").iterdir() if d.name not in GAMES)]
    for game in sys.argv[1:] or [g for g in known if (paths(g)[2].parent / "CMakeCache.txt").exists()]:
        start = time.time()
        rebuild(game)
        print(f"{game} rebuilt in {time.time() - start:.0f} s", flush=True)
