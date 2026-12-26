#!/usr/bin/env python3
"""Translates games again and rebuilds them, after a change to the recompiler. What has not changed is not compiled again.

    python3 tools/rebuild.py [ID …]     # every game with a build by default
    python3 tools/rebuild.py --check    # only says which ones another version of the recompiler translated
"""
import subprocess
import sys
import time

from games import GAMES, ROOT, loaded_code, paths

RECOMPILER = ROOT / "build/cmake"


def translation(game):
    """The game's build and the directory of its C."""
    build = paths(game)[2].parent
    cache = (build / "CMakeCache.txt").read_text().splitlines()
    return build, ROOT / next(line.split("=", 1)[1] for line in cache if line.startswith("PPC_GEN_DIR"))


def version(directory):
    path = directory / "recompiler.txt"
    return path.read_text().strip() if path.exists() else "unknown"


def rebuild(game):
    iso, dol, _, _ = paths(game)
    build, gen = translation(game)
    modules = [arg for m in GAMES.get(game, {}).get("modules", []) for arg in ("--module", m)]
    subprocess.run([RECOMPILER / "recomp/ppcrecomp", "emit", iso if modules else dol, gen, *modules, *loaded_code(game)], check=True,
                   stdout=subprocess.DEVNULL)
    subprocess.run(["cmake", "--build", build, "--target", "ppcrun", "ppcrun_native"], check=True, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    subprocess.run(["cmake", "--build", RECOMPILER, "--target", "ppcrecomp"], check=True, stdout=subprocess.DEVNULL)
    known = [*GAMES, *(d.name for d in (ROOT / "build/games").iterdir() if d.name not in GAMES)]
    built = [g for g in known if (paths(g)[2].parent / "CMakeCache.txt").exists()]
    if sys.argv[1:] == ["--check"]:
        for game in built:
            found, current = version(translation(game)[1]), version(RECOMPILER)
            print(game, "up to date" if found == current else f"to rebuild: translated by {found}, now {current}")
        sys.exit()
    for game in sys.argv[1:] or built:
        start = time.time()
        rebuild(game)
        print(f"{game} rebuilt in {time.time() - start:.0f} s", flush=True)
