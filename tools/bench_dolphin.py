#!/usr/bin/env python3
"""A game on our port against Dolphin, on the same scenes at the same resolution.

Usage: tools/bench_dolphin.py GM4P01 --card CARD [--repeat N] [--sides ours,dolphin,dolphin-default] [--out DIR]
       tools/bench_dolphin.py GM4P01 --report DIR [--save LABEL]

One launch plays the scenario tests/routes/<ID>/bench.txt, the same commands on both sides: those of the control
pipe (see tools/drive.py; waits in 1/60 s), plus "measure NAME SECONDS", "unlimited" (no speed limit from there) and
"capture NAME". Launches alternate between the sides. Each measure reports, for the game's process only, from the
kernel's counters: CPU time, CPU energy, instructions (proc_pid_rusage), GPU time (IOKit), and the frames shown, with how
regular they are (median, 99th percentile and longest time between two frames).

Both render 3x the original resolution in a 1280x960 window, Metal, sound mixed but muted, a copy of the same card
(it must already hold the game's save). "dolphin" has PrecisionFrameTiming off (no busy-waiting between frames, its
most frugal setting), "dolphin-default" keeps it. Do not touch the windows while it runs; a screenshot of each
measure is kept to check that the scenes match.

Judge on instructions per frame: they repeat within 1 % from run to run, where CPU time varies by 4 to 8 % and energy
by 13 to 27 %, as macOS moves the work between fast and efficient cores and changes their clock. Cycles per frame
check that fewer instructions are not slower ones (cache misses, stalls); compare them on several runs.
"""

import argparse
import ctypes
import json
import os
import re
import shutil
import statistics
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from games import ROOT, is_wii, keep_display_on, paths, save_result  # noqa: E402

DOLPHIN = Path("/Applications/Dolphin.app/Contents/MacOS/Dolphin")
class Rusage(ctypes.Structure):  # struct rusage_info_v6, <sys/resource.h>
    _fields_ = [("uuid", ctypes.c_uint8 * 16)] + [(n, ctypes.c_uint64) for n in (
        "user_time system_time pkg_idle_wkups interrupt_wkups pageins wired_size resident_size phys_footprint "
        "proc_start_abstime proc_exit_abstime child_user_time child_system_time child_pkg_idle_wkups "
        "child_interrupt_wkups child_pageins child_elapsed_abstime diskio_bytesread diskio_byteswritten "
        "cpu_time_qos_default cpu_time_qos_maintenance cpu_time_qos_background cpu_time_qos_utility "
        "cpu_time_qos_legacy cpu_time_qos_user_initiated cpu_time_qos_user_interactive billed_system_time "
        "serviced_system_time logical_writes lifetime_max_phys_footprint instructions cycles billed_energy "
        "serviced_energy interval_max_phys_footprint runnable_time flags user_ptime system_ptime pinstructions "
        "pcycles energy_nj penergy_nj secure_time_in_system secure_ptime_in_system neural_footprint "
        "lifetime_max_neural_footprint interval_max_neural_footprint").split()] + [("reserved", ctypes.c_uint64 * 9)]


LIBC = ctypes.CDLL(None)


class Timebase(ctypes.Structure):
    _fields_ = [("numer", ctypes.c_uint32), ("denom", ctypes.c_uint32)]


TIMEBASE = Timebase()
LIBC.mach_timebase_info(ctypes.byref(TIMEBASE))
TICK = TIMEBASE.numer / TIMEBASE.denom / 1e9  # seconds per mach tick


def gpu_seconds(pid):
    out = subprocess.run(["ioreg", "-r", "-c", "AGXDeviceUserClient", "-l", "-w0"], capture_output=True,
                         text=True).stdout
    total, usage = 0, []
    for line in out.splitlines():
        if '"AppUsage"' in line:
            usage = [int(n) for n in re.findall(r'"accumulatedGPUTime"=(\d+)', line)]
        elif '"IOUserClientCreator"' in line and f'"pid {pid},' in line:
            total += sum(usage)
    return total / 1e9


def counters(pid):
    r = Rusage()
    if LIBC.proc_pid_rusage(pid, 6, ctypes.byref(r)) != 0:
        sys.exit("the game stopped during the measurement (window closed?)")
    return {"t": time.monotonic(), "cpu": (r.user_time + r.system_time) * TICK,
            "pcpu": (r.user_ptime + r.system_ptime) * TICK, "energy": r.energy_nj / 1e9,
            "instructions": r.instructions, "cycles": r.cycles, "memory": r.phys_footprint / 2**20, "gpu": gpu_seconds(pid)}


class Side:
    """A running game that takes the scenario's commands."""

    def measure(self, name, seconds, out):
        self.wait_ready()
        before = counters(self.proc.pid)
        time.sleep(seconds)
        after = counters(self.proc.pid)
        load = os.getloadavg()[0]
        self.capture(name, out)
        wall = after["t"] - before["t"]
        d = {k: after[k] - before[k] for k in before}
        return {"window": name, "start": before["t"], "end": after["t"], "seconds": wall, "delta": d,
                "memory_mb": after["memory"], "load": load}

    def per_frame(self, window):  # once the game has stopped: Dolphin's frame log is complete only then
        d, wall = window.pop("delta"), window["seconds"]
        times = self.frame_times(window["start"], window["end"])
        frames = len(times)
        window.update({"fps": frames / wall, "p50_ms": times[frames // 2], "p99_ms": times[frames * 99 // 100],
                       "worst_ms": times[-1], "cpu_percent": 100 * d["cpu"] / wall, "p_core_share": d["pcpu"] / d["cpu"],
                       "cpu_watts": d["energy"] / wall, "instructions_per_frame": d["instructions"] / frames,
                       "cycles_per_frame": d["cycles"] / frames,
                       "cpu_ms_per_frame": 1000 * d["cpu"] / frames, "cpu_mj_per_frame": 1000 * d["energy"] / frames,
                       "gpu_ms_per_frame": 1000 * d["gpu"] / frames, "gpu_percent": 100 * d["gpu"] / wall})

    def frame_times(self, start, end):
        """The window's frame durations in ms, sorted. Both sides log them the same way; dated back from the stop."""
        at, inside = self.stopped, []
        for ms in reversed([float(t) for t in self.frame_log().read_text().split()]):
            if start <= at < end:
                inside.append(ms)
            at -= ms / 1000
        return sorted(inside)

    def capture(self, name, out):
        picture = Path(f"{out}-{name}.png")
        for _ in range(3):  # macOS now and then refuses one
            subprocess.run([ROOT / "tools" / "capture_window.sh", picture, str(self.proc.pid)])
            if picture.exists():
                break

    def play(self, scenario, out):
        results = []
        for line in scenario.read_text().splitlines():
            words = line.split("#")[0].split()
            if not words:
                continue
            if words[0] == "measure":
                results.append(self.measure(words[1], float(words[2]), out))
            elif words[0] == "unlimited":
                self.unlimited()
            elif words[0] == "capture":
                self.wait_ready()
                self.capture(words[1], out)
            else:
                self.command(words)
        return results

    def stop(self):
        self.stopped = time.monotonic()
        self.proc.terminate()
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()


def window_size(game):
    return (1280, 720 if is_wii(game) else 960)


def copy_save(source, target):
    """A memory card, or the folder of a Wii's storage."""
    if source.is_dir():
        shutil.rmtree(target, ignore_errors=True)
        shutil.copytree(source, target)
    else:
        shutil.copy(source, target)


class Ours(Side):
    def __init__(self, game, work, card, _):
        iso, dol, runtime, missing = paths(game)
        if missing:
            sys.exit(f"missing: {', '.join(map(str, missing))}")
        storage = work / ("ours.nand" if is_wii(game) else "ours.raw")
        copy_save(card, storage)
        pipe = work / "ours.pipe"
        pipe.unlink(missing_ok=True)
        os.mkfifo(pipe)
        self.marks, self.next_mark, self.log = set(), 0, work / "ours.times"
        self.proc = subprocess.Popen(
            [runtime / "ppcrun_native", dol, "--disc", iso, "--render", "--mute", "--frame-times", self.log, "--scale", "3", "--window",
             "{}x{}".format(*window_size(game)), "--control", pipe, "--nand" if is_wii(game) else "--memcard", storage], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
            text=True)
        threading.Thread(target=self.read_log, daemon=True).start()
        time.sleep(1)
        self.control = open(pipe, "w", buffering=1)

    def read_log(self):
        for line in self.proc.stderr:
            if line.startswith("frame "):
                self.last_frame = line.strip()
            elif line.startswith("control: mark "):
                self.marks.add(line.split()[-1])

    def command(self, words):
        self.control.write(" ".join(words) + "\n")

    def wait_ready(self):
        self.next_mark += 1
        self.control.write(f"mark m{self.next_mark}\n")
        while f"m{self.next_mark}" not in self.marks:
            if self.proc.poll() is not None:
                sys.exit("our port stopped")
            time.sleep(0.02)

    def unlimited(self):
        self.control.write("speed 60\n")

    def frame_log(self):
        return self.log


def sram_60hz():
    """The console's settings with the European 60 Hz option on, as our port has it (default: 50 Hz)."""
    settings = bytearray(20)
    settings[0x11], settings[0x13] = 0x40, 0x2C  # EuRGB60; stereo, set up
    words = struct.unpack(">4H", settings[12:20])
    settings[0:4] = struct.pack(">2H", sum(words) & 0xFFFF, sum(w ^ 0xFFFF for w in words) & 0xFFFF)
    slots = bytes(38) + b"\xff\xff" + bytes(4)  # flash IDs (none), then their checksums
    return bytes(4) + settings + slots


class Dolphin(Side):
    def __init__(self, game, work, card, precise):
        user = work / ("dolphin-default" if precise else "dolphin")  # kept: its shader cache stays warm
        for d in ("Config", "Pipes", "Logs"):
            (user / d).mkdir(parents=True, exist_ok=True)
        if is_wii(game):
            shutil.rmtree(user / "Wii", ignore_errors=True)
            for kind in ("00010000", "00010004"):  # discs, discs with a channel; it makes its own settings
                copy_save(card / "title" / kind, user / "Wii" / "title" / kind)
        else:
            copy_save(card, user / f"card.{'USA' if game[3] == 'E' else 'EUR'}.raw")  # Dolphin adds the disc's region
        pipe = user / "Pipes" / "p1"
        pipe.unlink(missing_ok=True)
        os.mkfifo(pipe)
        (user / "GC").mkdir(exist_ok=True)
        (user / "GC" / "SRAM.raw").write_bytes(sram_60hz())
        config = user / "Config"
        (config / "Dolphin.ini").write_text(
            f"[Core]\nGFXBackend = Metal\nPrecisionFrameTiming = {precise}\nSIDevice0 = 6\nSlotA = 1\nFastDiscSpeed = True\n"
            f"MemcardAPath = {user / 'card.raw'}\n[DSP]\nVolume = 0\n[Input]\nBackgroundInput = True\n[Interface]\nConfirmStop = False\nOnScreenDisplayMessages = False\nUsePanicHandlers = False\nSkipNKitWarning = True\n"
            "[General]\nHotkeysRequireFocus = False\n[Analytics]\nPermissionAsked = True\nEnabled = False\n"
            "[Display]\nRenderWindowWidth = {}\nRenderWindowHeight = {}\n".format(*window_size(game)))
        (config / "WiimoteNew.ini").write_text("[Wiimote1]\nSource = 0\n")  # the GameCube controller plays
        (config / "GFX.ini").write_text("[Settings]\nInternalResolution = 3\nLogRenderTimeToFile = True\n")
        (config / "GCPadNew.ini").write_text(
            "[GCPad1]\nDevice = Pipe/0/p1\nButtons/A = `Button A`\nButtons/B = `Button B`\nButtons/X = `Button X`\n"
            "Buttons/Start = `Button START`\n"
            "Main Stick/Up = `Axis MAIN Y +`\nMain Stick/Down = `Axis MAIN Y -`\n"
            "Main Stick/Left = `Axis MAIN X -`\nMain Stick/Right = `Axis MAIN X +`\n"
            "D-Pad/Up = `Button D_UP`\nD-Pad/Down = `Button D_DOWN`\nD-Pad/Left = `Button D_LEFT`\nD-Pad/Right = `Button D_RIGHT`\n")
        (config / "Hotkeys.ini").write_text(
            "[Hotkeys]\nDevice = Pipe/0/p1\nEmulation Speed/Disable Emulation Speed Limit = `Button Z`\n")
        for log in (user / "Logs").glob("*times*"):
            log.unlink()
        self.user = user
        self.proc = subprocess.Popen([DOLPHIN, "-u", user, "-b", "-e", paths(game)[0]], stdout=subprocess.DEVNULL,
                                     stderr=subprocess.DEVNULL)
        self.pipe = open(pipe, "w", buffering=1)
        self.clock = time.monotonic() + 1  # the emulation starts about a second after the process

    def sleep_fields(self, fields):
        self.clock += fields / 60
        time.sleep(max(0, self.clock - time.monotonic()))

    def command(self, words):
        if words[0] == "wait":
            self.sleep_fields(int(words[1]))
        elif words[0] == "press":
            button = words[1].upper()
            button = "D_" + button if button in ("UP", "DOWN", "LEFT", "RIGHT") else button
            self.pipe.write(f"PRESS {button}\n")
            self.sleep_fields(6)
            self.pipe.write(f"RELEASE {button}\n")
        elif words[0] == "stick":
            x, y = (min(1, max(0, 0.5 + int(v) / 208)) for v in words[1:3])  # Dolphin's full tilt is a real stick's: 104
            self.pipe.write(f"SET MAIN {x} {y}\n")
            self.sleep_fields(int(words[3]))
            self.pipe.write("SET MAIN 0.5 0.5\n")

    def wait_ready(self):
        pass

    def capture(self, name, out):
        super().capture(name, out)
        self.clock = time.monotonic()  # or the next press, late, would last no time

    def unlimited(self):
        self.pipe.write("PRESS Z\n")  # held: the hotkey lifts the limit while it is down

    def frame_log(self):
        return next((self.user / "Logs").glob("render_time*"))


SIDES = {"ours": (Ours, None), "dolphin": (Dolphin, False), "dolphin-default": (Dolphin, True)}


COLUMNS = (("instructions_per_frame", "instructions (M/image)", 1e-6), ("cycles_per_frame", "cycles (M/image)", 1e-6),
           ("p_core_share", "cœurs rapides (% du temps)", 100),  # cycles only compare at equal shares
           ("fps", "images/s", 1), ("p50_ms", "durée d'image p50 (ms)", 1), ("p99_ms", "p99 (ms)", 1),
           ("worst_ms", "pire (ms)", 1), ("cpu_percent", "CPU (% d'un cœur)", 1), ("cpu_ms_per_frame", "CPU (ms/image)", 1),
           ("cpu_mj_per_frame", "énergie CPU (mJ/image)", 1),
           ("gpu_ms_per_frame", "GPU (ms/image)", 1),
           ("memory_mb", "mémoire (Mo)", 1), ("load", "charge machine", 1))


MAX_LOAD = 6  # runnable threads (1 min average); a quiet machine running one game stays around 2 to 4


def wait_for_quiet():
    """Other work on the machine (a virtual machine, a build) slows either side at random."""
    told = False
    while True:
        out = subprocess.run(["top", "-l", "2", "-n", "0", "-s", "2"], capture_output=True, text=True).stdout
        idle = float(re.findall(r"([\d.]+)% idle", out)[-1])
        if idle > 75 and os.getloadavg()[0] < MAX_LOAD - 2:
            return
        if not told:
            print(f"waiting for the machine to be quiet ({idle:.0f}% idle, load {os.getloadavg()[0]:.0f})", flush=True)
        told = True
        time.sleep(10)


def quiet_runs(out):
    runs = [json.loads(p.read_text()) for p in sorted(out.glob("*.json"))]
    return runs, [r for r in runs if all(w["load"] <= MAX_LOAD for w in r["windows"])]


def medians(out):
    """For the page: measure -> side -> column -> median, and how many runs."""
    result = {}
    for run in quiet_runs(out)[1]:
        for w in run["windows"]:
            for key, _, factor in COLUMNS:
                result.setdefault(w["window"], {}).setdefault(run["side"], {}).setdefault(key, []).append(w[key] * factor)
    return {window: {side: {"runs": len(columns["fps"]), **{key: round(statistics.median(v), 1) for key, v in columns.items()}}
                     for side, columns in sides.items()} for window, sides in result.items()}


def report(out):
    """A markdown table per measure: median (smallest to largest) of the runs in `out`."""
    runs, quiet = quiet_runs(out)
    lines = [f"{len(runs) - len(quiet)} disturbed run(s) left out (load above {MAX_LOAD})."] if len(quiet) < len(runs) else []
    runs = quiet
    for window in dict.fromkeys(w["window"] for r in runs for w in r["windows"]):
        lines += ["", f"**{window}**", "", "| | passages | " + " | ".join(c[1] for c in COLUMNS) + " |",
                  "|---|" + "---|" * (len(COLUMNS) + 1)]
        for side in SIDES:
            rows = [w for r in runs if r["side"] == side for w in r["windows"] if w["window"] == window]
            cells = []
            for key, _, factor in COLUMNS:
                v = [r[key] * factor for r in rows if key in r]
                cells.append(f"{statistics.median(v):.1f} ({min(v):.1f}–{max(v):.1f})" if v else "—")
            if rows:
                lines.append(f"| {side} | {len(rows)} | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def save(game, label, out):
    """Adds the results to the repository's history and to docs/games.json (figures only, never screenshots)."""
    save_result(game, "speed", medians(out))
    def run(*cmd):
        return subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT).stdout.strip()
    commit = run("git", "rev-parse", "--short", "HEAD") + ("+" if run("git", "status", "--porcelain", "-uno") else "")
    dolphin = run("defaults", "read", "/Applications/Dolphin.app/Contents/Info", "CFBundleShortVersionString")
    path = ROOT / "docs" / "benchmarks" / f"{game}.md"
    path.parent.mkdir(exist_ok=True)
    if not path.exists():
        path.write_text(f"# {game} face à Dolphin\n\nProduit par `tools/bench_dolphin.py {game} --save` ; médiane "
                        "(min–max). Méthode : en-tête du script.\n")
    with path.open("a") as f:
        f.write(f"\n## {time.strftime('%Y-%m-%d')} — {label}\n\nCommit `{commit}`, "
                f"{run('sysctl', '-n', 'machdep.cpu.brand_string')}, Dolphin {dolphin}.\n{report(out)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game", nargs="?")
    parser.add_argument("--scenario", type=Path, help="instead of the game's bench.txt")
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--sides", default="ours,dolphin,dolphin-default")
    parser.add_argument("--card", type=Path, help="memory card (Wii: storage folder) that already holds the game's save")
    parser.add_argument("--out", type=Path, default=ROOT / "build" / "bench")
    parser.add_argument("--report", type=Path, help="only print the results kept in this directory")
    parser.add_argument("--save", metavar="LABEL", help="also append the results to docs/benchmarks/<ID>.md, and show them on the page (docs/games.json)")
    args = parser.parse_args()
    if args.report:
        print(report(args.report))
        if args.save:
            save(args.game, args.save, args.report)
        return
    if not args.game or not args.card:
        parser.error("a game ID and --card are required")
    scenario = args.scenario or ROOT / "tests" / "routes" / args.game / "bench.txt"
    work = args.out / "work"
    work.mkdir(parents=True, exist_ok=True)
    sides = args.sides.split(",")
    keep_display_on()
    for i in range(args.repeat):
        for name in sides[i % len(sides):] + sides[:i % len(sides)]:  # rotate the order: heat, background load
            cls, option = SIDES[name]
            wait_for_quiet()
            tag = args.out / f"{args.game}-{name}-{int(time.time())}"
            side = cls(args.game, work, args.card, option)
            try:
                windows = side.play(scenario, tag)
            finally:
                side.stop()
            for w in windows:
                side.per_frame(w)
            Path(f"{tag}.json").write_text(json.dumps({"side": name, "game": args.game, "windows": windows}))
            print(name, [(w["window"], round(w["fps"], 1), round(w["cpu_percent"], 1)) for w in windows], flush=True)
            time.sleep(5)
    print(report(args.out))
    if args.save:
        save(args.game, args.save, args.out)


if __name__ == "__main__":
    main()
