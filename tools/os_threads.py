#!/usr/bin/env python3
"""Lists the guest OS threads in a RAM dump (ppcrun --dump-ram), to see what a stuck game waits for.

Usage: tools/os_threads.py ram.bin
Reads the SDK's active thread list (head at 0x800000DC, current thread at 0x800000E4) and prints, per thread, its
state, priority, the queue it waits on, and its saved PC and LR (the caller of the wait).
Layout of OSThread (Dolphin SDK): context 0x000 (gpr at 0x00, lr 0x84, srr0 0x198), state u16 0x2C8,
priority 0x2D0, queue 0x2DC, linkActive next 0x2FC.
"""

import struct
import sys

STATES = {0: "exited?", 1: "ready", 2: "running", 4: "waiting", 8: "moribund"}


def main():
    ram = open(sys.argv[1], "rb").read()

    def u32(addr):
        a = addr & 0x01FFFFFF
        return struct.unpack(">I", ram[a:a + 4])[0] if a + 4 <= len(ram) else 0

    def u16(addr):
        a = addr & 0x01FFFFFF
        return struct.unpack(">H", ram[a:a + 2])[0]

    current = u32(0x800000E4)
    thread, seen = u32(0x800000DC), set()
    while thread and thread not in seen and len(seen) < 64:
        seen.add(thread)
        state = u16(thread + 0x2C8)
        queue = u32(thread + 0x2DC)
        mark = " (current)" if thread == current else ""
        print(f"thread {thread:08X}{mark}: {STATES.get(state, state)}, priority {u32(thread + 0x2D0)}, "
              f"waits on {queue:08X}, pc {u32(thread + 0x198):08X}")
        # EABI frames: back chain at 0(r1), the caller's saved LR at 4 of the next frame.
        sp, calls = u32(thread + 0x04), []
        while sp and len(calls) < 12:
            sp = u32(sp)
            if sp:
                calls.append(f"{u32(sp + 4):08X}")
        print("    called from " + " < ".join(calls))
        thread = u32(thread + 0x2FC)


if __name__ == "__main__":
    main()
