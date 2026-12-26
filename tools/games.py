"""Where each game's disc and builds are, shared by tests/regression and tools/drive.py.

Discs default to ~/roms/gamecube/...; override with PPC_ISO_<GAMEID>. Builds default to build/<dir> (each native
build is translated from one game); override with PPC_BUILD_<GAMEID>. Any other game is found by its disc's ID,
and built in build/games/<ID> by tools/try_game.py.
"""

import json
import os
import subprocess
import time
from pathlib import Path

import readme

ROOT = Path(__file__).resolve().parents[1]
WII = ROOT / "build" / "discs"  # discs converted to RVZ by Dolphin (Wii), or unpacked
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
    "RMCP01": {  # Mario Kart Wii
        "iso": WII / "RMCP01.rvz",
        "build": ROOT / "build" / "cmake-rmc",
        "modules": ["rel/StaticR.rel@805102E0,809BD6E0"],  # where the game loads it, and its bss
    },
    "RSBE01": {  # Super Smash Bros. Brawl
        "iso": Path.home() / "roms" / "wii" / "Super Smash Bros. Brawl (USA) (Rev 2).nkit.iso",
        "build": ROOT / "build" / "games" / "RSBE01" / "cmake",
        "modules": ["module/sora_melee.rel@8070A940,80B84DC0"],  # always loaded there, unlike stages and characters
    },
    "RFEP01": {  # Fire Emblem: Radiant Dawn
        "iso": WII / "Fire Emblem - Radiant Dawn (Europe) (En,Fr,De,Es,It).rvz",
        "build": ROOT / "build" / "games" / "RFEP01" / "cmake",
    },
}


def keep_display_on():
    """A sleeping display hides the windows from the captures, and changes the load."""
    subprocess.Popen(["caffeinate", "-d", "-u", "-t", "5", "-w", str(os.getpid())])
    subprocess.Popen(["caffeinate", "-d", "-w", str(os.getpid())])


def is_wii(game_id):
    return game_id[0] in "RS"


def disc_id(disc):
    with open(disc, "rb") as f:
        head = f.read(0x5E)
    return head[0x58:] if head[:4] == b"RVZ\1" else head[:6]


def discs():
    """Every disc image of ROMS, of its neighbour for the Wii and of WII, whose converted discs win: ID -> path."""
    return {disc_id(p).decode("ascii", "replace"): p for folder in (ROMS, ROMS.with_name("wii"), WII) if folder.exists()
            for p in sorted(folder.iterdir()) if p.suffix in (".iso", ".gcm", ".rvz")}


def paths(game_id):
    """Returns (iso, dol, runtime directory) and the list of those that are missing."""
    if game_id not in GAMES:
        iso = Path(os.environ.get(f"PPC_ISO_{game_id}") or discs().get(game_id, ROMS / game_id))
        runtime = Path(os.environ.get(f"PPC_BUILD_{game_id}", ROOT / "build" / "games" / game_id / "cmake")) / "runtime"
        return iso, iso, runtime, [p for p in (iso, runtime / "ppcrun_native") if not p.exists()]
    g = GAMES[game_id]
    iso = Path(os.environ.get(f"PPC_ISO_{game_id}", g["iso"]))
    build = Path(os.environ.get(f"PPC_BUILD_{game_id}", g["build"]))
    dol = ROOT / "build" / f"{game_id}.dol"
    if not dol.exists():
        dol = iso  # its main executable is read from it
    runtime = build / "runtime"
    missing = [p for p in (iso, dol, runtime / "ppcrun", runtime / "ppcrun_native") if not p.exists()]
    return iso, dol, runtime, missing


def loaded_code(game_id):
    """The recompiler's arguments for the code the runtime saw this game load, if any (runtime/loaded_code.hpp)."""
    directory = CARDS / game_id / "code"
    return ["--loaded", directory] if directory.exists() else []


def save_result(game_id, kind, value):
    """Records a measure in docs/games.json, which the site and the README show."""
    path = ROOT / "docs" / "games.json"
    games = json.loads(path.read_text())
    games.setdefault(game_id, {})[kind] = {"date": time.strftime("%Y-%m-%d"), "values": value}
    path.write_text(json.dumps(games, indent=1, ensure_ascii=False) + "\n")
    readme.update()
