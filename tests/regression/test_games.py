"""Non-regression checks on the user's own discs (skipped when a disc or a build is missing).

Run from the repository root:  python3 -m unittest discover -s tests/regression -v
Discs and builds: tools/games.py (PPC_ISO_<GAMEID>, PPC_BUILD_<GAMEID> override them).
"""

import array
import math
import subprocess
import sys
import tempfile
import unittest
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from games import GAMES, paths  # noqa: E402

# Per game: a run that reaches sound (presses, hardware accesses, first second to check).
SOUND = {
    "GFEP01": {
        "input": ",".join(f"{300 + 90 * k}:0x100" for k in range(80)),  # A every 1.5 s: warning, then the intro
        "sound_mmio": 8_000_000,
        "sound_from": 18.0,
    },
    "GM4P01": {"input": None, "sound_mmio": 5_000_000, "sound_from": 0.0},
    "GOME01": {"input": None, "sound_mmio": 4_000_000, "sound_from": 62.0},  # the logos are silent
    "RMCP01": {"input": None, "sound_mmio": 3_000_000, "sound_from": 3.0},
    "RFEP01": {"input": None, "sound_mmio": 3_000_000, "sound_from": 0.0},
}
TRACE_MMIO = 300_000
MIN_RMS = 300  # of 32767: well above silence, well below any real mix


def game(game_id):
    iso, dol, runtime, missing = paths(game_id)
    if missing:
        raise unittest.SkipTest(f"{game_id}: missing {', '.join(map(str, missing))}")
    return SOUND[game_id], iso, dol, runtime


def run(binary, dol, iso, *args, tmp):
    """Runs headless with a fresh memory card and Wii storage; returns stdout (the hardware access log)."""
    card = Path(tmp) / f"{binary.name}.raw"
    result = subprocess.run([binary, dol, "--disc", iso, "--memcard", card, "--nand", card.with_suffix(".nand"), *args],
                            capture_output=True, text=True, timeout=600)
    if result.returncode != 0:
        raise AssertionError(f"{binary.name} exited with {result.returncode}:\n{result.stderr[-2000:]}")
    return result.stdout


def rms(path, from_second):
    with wave.open(str(path)) as w:
        skip = int(from_second * w.getframerate()) * w.getnchannels()
        samples = array.array("h", w.readframes(w.getnframes()))[skip:]
    return math.sqrt(sum(s * s for s in samples) / len(samples)) if samples else 0.0


class GameTests:
    game_id = None

    def test_native_matches_interpreter(self):
        """Recompiled code and the reference interpreter make the same hardware accesses, registers and RAM."""
        _, iso, dol, runtime = game(self.game_id)
        with tempfile.TemporaryDirectory() as tmp:
            modules = [a for m in GAMES[self.game_id].get("modules", []) for a in ("--module", m)]
            interpreted = run(runtime / "ppcrun", dol, iso, "--max-mmio", str(TRACE_MMIO), *modules, tmp=tmp)
            native = run(runtime / "ppcrun_native", dol, iso, "--max-mmio", str(TRACE_MMIO), tmp=tmp)
        self.assertIn("state digest", native)
        if interpreted != native:
            first = next(i for i, (a, b) in enumerate(zip(interpreted.splitlines(), native.splitlines())) if a != b)
            self.fail(f"first difference at line {first + 1}:\n  interpreter: {interpreted.splitlines()[first]}\n"
                      f"  native:      {native.splitlines()[first]}")

    def test_sound_is_not_silent(self):
        g, iso, dol, runtime = game(self.game_id)
        with tempfile.TemporaryDirectory() as tmp:
            wav = Path(tmp) / "out.wav"
            args = ["--wav", wav, "--max-mmio", str(g["sound_mmio"])]
            if g["input"]:
                args += ["--input", g["input"]]
            run(runtime / "ppcrun_native", dol, iso, *args, tmp=tmp)
            level = rms(wav, g["sound_from"])
        self.assertGreater(level, MIN_RMS, f"sound level {level:.0f} after {g['sound_from']} s")


class FireEmblem(GameTests, unittest.TestCase):
    game_id = "GFEP01"


class MarioKart(GameTests, unittest.TestCase):
    game_id = "GM4P01"


class MarioTennis(GameTests, unittest.TestCase):
    game_id = "GOME01"


class MarioKartWii(GameTests, unittest.TestCase):
    game_id = "RMCP01"


class RadiantDawn(GameTests, unittest.TestCase):
    game_id = "RFEP01"


if __name__ == "__main__":
    unittest.main()
