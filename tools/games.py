"""Where each game's disc and builds are, shared by tests/regression and tools/drive.py.

Discs default to ~/roms/gamecube/...; override with PPC_ISO_<GAMEID>. Builds default to build/<dir> (each native
build is translated from one game); override with PPC_BUILD_<GAMEID>.
"""

import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ROMS = Path.home() / "roms" / "gamecube"
CARDS = Path.home() / "Library" / "Application Support" / "ppcrecomp"

GAMES = {
    "GFEP01": {
        "iso": ROMS / "Fire Emblem - Path of Radiance (Europe) (En,Fr,De,Es,It).iso",
        "build": ROOT / "build" / "cmake",
    },
    "GM4P01": {
        "iso": ROMS / "Mario Kart - Double Dash!! (Europe) (En,Fr,De,Es,It).iso",
        "build": ROOT / "build" / "cmake-gm4",
    },
    "GOME01": {
        "iso": Path.home() / "roms" / "wii" / "Mario Power Tennis (USA) (Rev 1).nkit.iso",  # GameCube, NKit
        "build": ROOT / "build" / "cmake-gome",
    },
}


def paths(game_id):
    """Returns (iso, dol, runtime directory) and the list of those that are missing."""
    g = GAMES[game_id]
    iso = Path(os.environ.get(f"PPC_ISO_{game_id}", g["iso"]))
    build = Path(os.environ.get(f"PPC_BUILD_{game_id}", g["build"]))
    dol = ROOT / "build" / f"{game_id}.dol"
    runtime = build / "runtime"
    missing = [p for p in (iso, dol, runtime / "ppcrun", runtime / "ppcrun_native") if not p.exists()]
    return iso, dol, runtime, missing
