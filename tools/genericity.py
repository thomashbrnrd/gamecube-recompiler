#!/usr/bin/env python3
"""What in Mako is written for one game only.

    python3 tools/genericity.py [--save]     # --save: docs/games.json, shown by docs/games.html

Game-specific lines are those of the table entries and tests that name a game (its ID, or the first three letters) in
the sources, and the module addresses of tools/games.py, over all the lines of the recompiler and the runtime.
The share of code translated is left out on purpose: some discs keep data among their code (27 % for Mario Power Tennis).
"""
import argparse
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor

from games import GAMES, ROOT, discs, save_result

SOURCES = [p for d in ("ppc", "recomp/src", "runtime") for p in sorted((ROOT / d).iterdir())
           if p.suffix in (".c", ".cpp", ".h", ".hpp", ".mm")]
KINDS = {"glyphs.cpp": "button icons", "render.cpp": "button layout"}
RECOMPILER = ROOT / "build/cmake/recomp/ppcrecomp"


def entry_lines(lines, first):
    """Number of lines of the statement or table entry that starts there: until its brackets close."""
    depth = 0
    for i, line in enumerate(lines[first:], 1):
        code = line.split("//")[0]
        depth += sum(code.count(c) for c in "({") - sum(code.count(c) for c in ")}")
        if depth <= 0:
            return i
    return len(lines) - first


def specific(game, sources):
    """Lines written for that game, by kind."""
    found = {}
    name = re.compile(f'"({game}|{game[:3]})"')
    for path, lines in sources.items():
        for i, line in enumerate(lines):
            if name.search(line):
                kind = KINDS.get(path.name, path.name)
                found[kind] = found.get(kind, 0) + entry_lines(lines, i)
    if modules := GAMES.get(game, {}).get("modules"):
        found["module address"] = len(modules)
    return found


def measure(game, disc, sources):
    files = subprocess.run([RECOMPILER, "files", disc], capture_output=True, text=True, errors="replace", check=True).stdout
    total = sum(map(len, sources.values()))
    lines = specific(game, sources)
    return {"specific_percent": round(100 * sum(lines.values()) / total, 2), "specific_lines": sum(lines.values()),
            "total_lines": total, "adaptations": sorted(lines),
            "interpreted_modules": len(re.findall(r"\.rel$", files, re.M | re.I)) - lines.get("module address", 0),
            "speed_profile": (ROOT / "build/profiles" / f"{game}.profdata").exists()}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--save", action="store_true")
    args = parser.parse_args()
    sources = {p: p.read_text().splitlines() for p in SOURCES}
    found = {**discs(), **{g: v["iso"] for g, v in GAMES.items() if v["iso"].exists()}}
    with ThreadPoolExecutor(4) as pool:
        results = dict(zip(found, pool.map(lambda g: measure(g, found[g], sources), found)))
    print("| Jeu | Code propre au jeu | Adaptations | Modules interprétés | Profil de vitesse |\n"
          "|---|---|---|---|---|")
    for game, r in sorted(results.items()):
        print(f"| `{game}` | {r['specific_percent']} % ({r['specific_lines']} lignes) | {', '.join(r['adaptations']) or '—'} | "
              f"{r['interpreted_modules']} | {'oui' if r['speed_profile'] else '—'} |")
        if args.save:
            save_result(game, "generic", r)


if __name__ == "__main__":
    main()
