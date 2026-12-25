#!/usr/bin/env python3
"""Tells the launcher which games run on their native build: those marked "Playable" in docs/games.json.

Usage: launcher/register_native.py

Links each build in ~/Library/Application Support/Mako/Native/<ID>: "game", the executable, and "disc", an image it can
read. The other games go to Dolphin. Links, so that a rebuilt game is picked up at once.
"""

import json
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from games import paths  # noqa: E402

NATIVE = Path.home() / "Library" / "Application Support" / "Mako" / "Native"

shutil.rmtree(NATIVE, ignore_errors=True)  # links only
for game_id, game in json.loads((ROOT / "docs" / "games.json").read_text()).items():
    iso, _, runtime, _ = paths(game_id)
    binary = runtime / "ppcrun_native"
    if game.get("state") != "Playable" or not iso.exists() or not binary.exists():
        continue
    folder = NATIVE / game_id
    folder.mkdir(parents=True)
    (folder / "game").symlink_to(binary)
    (folder / "disc").symlink_to(iso)
    print(game_id, game["name"])
