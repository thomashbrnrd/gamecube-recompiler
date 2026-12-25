"""Drives the player's kart to the finish of a race (`autorace` in a route of tools/drive.py).

The kart waits on the grid while a computer player's first lap is recorded, then follows that lap: any track will do.
Memory is read through the control pipe (`peek`, runtime/control.hpp).
"""

import math
import struct
import time

# Per game: pointers to the position (x, y, z) of player N's kart, and to its progress (1.0 at the start, +1 per lap).
RACES = {"RMCP01": {"position": "809C18F8 20 {n:X} 0 8 90 4 68", "progress": "809BD730 C {n:X} C", "laps": 3}}
STEP = 6  # fields between two decisions


class Race:
    def __init__(self, game, control, log):
        self.game, self.control, self.log = RACES[game], control, open(log, errors="replace")
        self.log.seek(0, 2)

    def step(self, player, command):
        """Reads the player's position and progress, and queues what follows."""
        for what in ("position", "progress"):
            self.control.write("peek " + self.game[what].format(n=4 * player) + "\n")
        self.control.write(command + "\n")
        self.control.flush()
        values, line, since = [], "", time.monotonic()
        while len(values) < 2:
            line += self.log.readline()
            if line.endswith("\n"):
                if line.startswith("control: peek"):
                    values.append([struct.unpack(">f", bytes.fromhex(w))[0] for w in line.split()[3:]])
                line = ""
            elif time.monotonic() - since > 30:
                raise TimeoutError("the game no longer answers")
            else:
                time.sleep(0.002)
        (x, _, z, _), (progress, *_) = values
        return (x, z), progress

    def record_lap(self, player):
        path, progress = [], 0
        while progress < 2.02:  # a little of the second lap: it starts at speed, unlike the first
            at, progress = self.step(player, f"wait {STEP}")
            if not path or math.dist(path[-1], at) > 100:
                path.append(at)
        return path

    def run(self):
        path = self.record_lap(1)
        print(f"lap recorded: {len(path)} points")
        self.control.write("speed 2\n")  # faster, the answers come too late and the kart slows down between them
        nearest, last, stuck, steer, progress = 0, None, 0, 0, 0
        while progress < 1 + self.game["laps"]:
            back = stuck > 12  # against a wall: reverse, wheels the other way
            at, progress = self.step(0, f"stick {-steer} 0 60 b" if back else f"stick {steer} 0 {STEP} a")
            if back:
                stuck, last = 0, None
                continue
            # An order takes effect one step later: aim from where the kart will be.
            then = (2 * at[0] - last[0], 2 * at[1] - last[1]) if last else at
            nearest = min(((nearest + k) % len(path) for k in range(40)), key=lambda i: math.dist(path[i], then))
            ahead = nearest
            while math.dist(path[ahead], then) < 1000:
                ahead = (ahead + 1) % len(path)
            if last and math.dist(at, last) > 20:
                heading = math.atan2(at[1] - last[1], at[0] - last[0])
                wanted = math.atan2(path[ahead][1] - then[1], path[ahead][0] - then[0])
                turn = (wanted - heading + math.pi) % (2 * math.pi) - math.pi
                steer = max(-127, min(127, int(turn * 200)))
                stuck = 0
            elif last:
                stuck += 1
            last = at
        self.control.write("speed 4\n")
        print("finished")
