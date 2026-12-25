#!/usr/bin/env python3
"""Writes the README's tables of games and measures from docs/games.json, which the site reads too.

    python3 tools/readme.py     # after changing docs/games.json by hand; saving a measure does it

Each table sits between <!-- NAME --> and <!-- /NAME --> in the README.
"""

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STATES = {"Playable": "**jouable**", "In game": "en jeu", "Menus": "menus", "Does not start": "ne démarre pas"}
SCENES = {"map": "carte", "race": "course", "fight": "combat"}


def table(*rows):
    head, *body = ["| " + " | ".join(row) + " |" for row in rows]
    return "\n".join([head, "|---" * len(rows[0]) + "|", *body])


def number(value):
    return f"{value:.1f}".replace(".", ",")


def versus(scene, key):
    ours, theirs = scene["ours"][key], scene["dolphin"][key]
    return " / ".join(f"**{number(v)}**" if v < other else number(v) for v, other in ((ours, theirs), (theirs, ours)))


def played(games):
    rows = sorted(games, key=lambda g: (list(STATES).index(g["state"]), g["name"]))
    return table(("Jeu", "Console", "État"), *((g["name"], g["console"], f"{STATES[g['state']]} : {g['note_fr']}") for g in rows))


def measured(games):
    rows, dates = [], []
    for g in games:
        # The last scene is the heaviest, as in docs/site.js.
        scenes = [s for s in g.get("speed", {}).get("values", {}).items() if s[0] != "unlimited"]
        if not scenes:
            continue
        name, scene = scenes[-1]
        screens = [s["match"] for s in g.get("image", {}).get("values", {}).values()]
        image = f"{number(sum(screens) / len(screens))} % ({len(screens)} écrans)" if screens else "–"
        dates.append(g["speed"]["date"])
        rows.append((f"{g['name']} ({SCENES.get(name, name)})", image, *(versus(scene, k) for k in ("instructions_per_frame", "cpu_percent", "p99_ms"))))
    head = "Jeu (scène)", "Image conforme", "Instructions par image (M)", "Temps CPU (% d'un cœur)", "99 % des images en moins de (ms)"
    return table(head, *rows) + f"\n\nMako / Dolphin, le meilleur en gras (le plus bas). Dernière mesure : {'/'.join(reversed(max(dates).split('-')))}."


def update(root=ROOT):
    games = list(json.loads((root / "docs" / "games.json").read_text()).values())
    readme = root / "README.md"
    text = readme.read_text()
    for name, content in (("games", played(games)), ("measures", measured(games))):
        text, found = re.subn(f"(<!-- {name} -->\n).*?(<!-- /{name} -->)", lambda m: f"{m[1]}{content}\n{m[2]}", text, flags=re.S)
        assert found == 1, f"README.md: no place for {name}"
    readme.write_text(text)


if __name__ == "__main__":
    update()
