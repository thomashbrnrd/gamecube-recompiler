#!/usr/bin/env python3
"""Records which code runs often in a played scene, and sets the game's build to be optimised for it.

Usage: tools/record_profile.py GM4P01

Plays the game's route with an instrumented executable (build/<dir>-record), then writes build/profiles/<ID>.profdata
and points the normal build at it (PPC_PROFILE): rebuild that one afterwards. The route is not the benchmark's scene,
so that benchmarks show what the profile brings elsewhere. Worth redoing after a large change of the generated code.
"""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

from games import ROOT, paths

ROUTES = {"GFEP01": "prologue-map", "GM4P01": "race-2p", "RMCP01": "race-2p", "RSBE01": "fight", "RFEP01": "fight",
          "GOME01": "match"}


def cache(build):
    lines = (build / "CMakeCache.txt").read_text().splitlines()
    return {line.split(":")[0]: line.split("=", 1)[1] for line in lines if ":" in line and "=" in line}


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in ROUTES:
        sys.exit(__doc__)
    game = sys.argv[1]
    build = paths(game)[2].parent
    record, profile = build.with_name(build.name + "-record"), ROOT / "build" / "profiles" / f"{game}.profdata"
    settings = cache(build)
    # The packages Aurora downloaded for the normal build serve again.
    packages = [f"-DFETCHCONTENT_SOURCE_DIR_{p.name[:-4].upper()}={p}" for p in (build / "_deps").glob("*-src")]
    subprocess.run(["cmake", "-S", ROOT, "-B", record, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DPPC_PROFILE=RECORD",
                    *(f"-D{name}={settings[name]}" for name in ("PPC_GEN_DIR", "AURORA_DIR")), *packages], check=True)
    subprocess.run(["cmake", "--build", record, "--target", "ppcrun", "ppcrun_native"], check=True)
    profile.parent.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        raw = Path(tmp) / "play.profraw"
        # %c: counters go to the file as they change, since the route ends by stopping the game.
        env = os.environ | {f"PPC_BUILD_{game}": str(record), "LLVM_PROFILE_FILE": f"{raw}%c"}
        subprocess.run([sys.executable, ROOT / "tools" / "drive.py", ROOT / "tests" / "routes" / game / f"{ROUTES[game]}.txt",
                        "--out", tmp], env=env, check=True)
        subprocess.run(["xcrun", "llvm-profdata", "merge", "-o", profile, raw], check=True)
    subprocess.run(["cmake", "-B", build, f"-DPPC_PROFILE={profile}"], check=True)
    print(f"{profile}\nnow: cmake --build {build}")


if __name__ == "__main__":
    main()
