#!/usr/bin/env python3
"""Writes the tables of docs/README.md, which is also the site's home page, from docs/games.json.

    python3 tools/readme.py     # after changing docs/games.json by hand; saving a measure does it

Each table sits between <!-- NAME --> and <!-- /NAME --> in the README.
"""

import datetime
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STATES = ["Playable", "In game", "Menus", "Does not start"]


def table(*rows):
    head, *body = ["| " + " | ".join(row) + " |" for row in rows]
    return "\n".join([head, "|---" * len(rows[0]) + "|", *body])


def versus(scene, key):
    ours, theirs = scene["ours"][key], scene["dolphin"][key]
    return " / ".join(f"**{v:.1f}**" if v < other else f"{v:.1f}" for v, other in ((ours, theirs), (theirs, ours)))


def played(games):
    count = [g["state"] for g in games].count
    intro = f"{len(games)} games tried so far as native programs: {count('Playable')} are playable, and {count('In game')} more get into the game. There are still flaws to fix."
    rows = sorted(games, key=lambda g: (STATES.index(g["state"]), g["name"]))
    return intro + "\n\n" + table(("Game", "Console", "State", "How far"), *((g["name"], g["console"], g["state"], g["note"]) for g in rows))


def measured(games):
    rows, scenes = [], []
    for g in games:
        # The last scene is the heaviest, as in docs/site.js.
        name, scene = ([(None, None)] + [s for s in g.get("speed", {}).get("values", {}).items() if s[0] != "unlimited"])[-1]
        if scene:
            scenes.append(scene)
            rows.append((f"{g['name']} ({name.replace('-', ' ')})", *(versus(scene, k) for k in ("instructions_per_frame", "cpu_mj_per_frame"))))
    fewer, lighter = (sum(s["ours"][k] < s["dolphin"][k] for s in scenes) for k in ("instructions_per_frame", "cpu_mj_per_frame"))
    date = datetime.date.fromisoformat(max(g["speed"]["date"] for g in games if "speed" in g))
    return (table(("Mako / Dolphin", "Instructions per frame (M)", "Processor energy per frame (mJ)"), *rows)
            + f"\n\nLast measured on {date.day} {date:%B %Y}. Mako needs fewer instructions in {fewer} of these {len(scenes)} games, and less energy in {lighter}.")


def update(root=ROOT):
    games = list(json.loads((root / "docs" / "games.json").read_text()).values())
    readme = root / "docs" / "README.md"
    text = readme.read_text()
    for name, content in (("games", played(games)), ("measures", measured(games))):
        text, found = re.subn(f"(<!-- {name} -->\n).*?(<!-- /{name} -->)", lambda m: f"{m[1]}\n{content}\n\n{m[2]}", text, flags=re.S)
        assert found == 1, f"README.md: no place for {name}"
    readme.write_text(text)


if __name__ == "__main__":
    update()
