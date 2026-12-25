#!/usr/bin/env python3
"""Asks Dolphin's interpreter what each Gekko instruction does to tricky values: writes tests/data/semantics.bin.

Usage: tools/dolphin_semantics.py [--per-op 24] [--jit]

Builds a small GameCube program of our own (no game involved): for each case, it loads the registers, runs one
instruction and stores the outcome. Dolphin runs it, and its debugging port (GDB protocol, local) gives the memory
back. tests/test_dolphin.cpp then compares our semantics with the file, without Dolphin.

Records are big-endian. Input, 96 bytes: instruction, rA, rB, rD before (or rS), XER, CR, GQR1, FPSCR, then doubles
fA fB fC as (ps0, ps1) pairs, then 16 bytes of memory. Output, 56 bytes: rD, rA, CR, XER, fD (ps0, ps1), the memory,
an unused word, FPSCR. Registers: rD/rS = r3, rA = r4, rB = r5; fD = f1 (1.5, -2.5 before), fA = f2, fB = f3, fC = f4.
"""

import argparse
import random
import re
import socket
import struct
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOLPHIN = "/Applications/Dolphin.app/Contents/MacOS/Dolphin"
CODE, INPUT, OUTPUT, DONE = 0x80010000, 0x80400000, 0x80800000, 0x80003000
IN_SIZE, OUT_SIZE, MEMORY = 96, 56, 32  # MEMORY: offset of the 16 bytes in an output record

rng = random.Random(1)


def d(op, rt, ra, imm):
    return op << 26 | rt << 21 | ra << 16 | (imm & 0xFFFF)


def x(op, rt, ra, rb, xo, rc=0):
    return op << 26 | rt << 21 | ra << 16 | rb << 11 | xo << 1 | rc


def spr(op, rt, n):  # mtspr 467, mfspr 339
    return x(31, rt, n & 31, n >> 5, op)


# --- Values

INTS = [0, 1, 2, 31, 32, 33, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFE, 0xFFFFFFFF]
SINGLES = [0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC12345, 0x7F812345, 0x00000001,
           0x807FFFFF, 0x00800000, 0x7F7FFFFF, 0x3EAAAAAB, 0x40490FDB, 0x477FFF00, 0x4F000000, 0xCF000000]
DOUBLES = [0x3FF0000010000000, 0x3FF0000030000000, 0x3FF000001FFFFFFF, 0x47EFFFFFF0000000, 0x47EFFFFFEFFFFFFF, 0x3810000000000000,
           0x380FFFFFFFFFFFFF, 0x36A0000000000000, 0x3690000000000000, 0x7FF0000000000001, 0x0000000000000001, 0x7FEFFFFFFFFFFFFF,
           0x41DFFFFFFFC00000, 0x41E0000000000000, 0xC1E0000000200000, 0x3FE0000000000000, 0x3FF8000000000000, 0x4004000000000000]


def integer():
    return rng.choice(INTS) if rng.random() < 0.6 else rng.getrandbits(32)


def single():  # as the double an FPR holds
    r = rng.random()
    bits = rng.choice(SINGLES) if r < 0.45 else rng.getrandbits(32) if r < 0.55 else (
        rng.getrandbits(1) << 31 | rng.randint(110, 144) << 23 | rng.getrandbits(23))
    sign, exp, man = bits >> 31, bits >> 23 & 0xFF, bits & 0x7FFFFF
    if exp == 0xFF:
        return sign << 63 | 0x7FF << 52 | man << 29
    return struct.unpack(">Q", struct.pack(">d", struct.unpack(">f", struct.pack(">I", bits))[0]))[0]


def double():
    r = rng.random()
    if r < 0.3:
        return rng.choice(DOUBLES) ^ rng.getrandbits(1) << 63
    return single() if r < 0.55 else rng.getrandbits(1) << 63 | rng.randint(980, 1070) << 52 | rng.getrandbits(52)


def positive():
    return (single() if rng.random() < 0.7 else rng.randint(860, 1160) << 52 | rng.getrandbits(52)) & ~(1 << 63)


# --- Instructions: (name, function making a word, value kind for FPRs, uses memory)

OPS = []


def op(name, make, fp=single, memory=False):
    OPS.append((name, make, fp, memory))


def bit():
    return rng.getrandbits(1)


def imm():
    return rng.choice([0, 1, 0x7FFF, 0x8000, 0xFFFF, rng.getrandbits(16)])


for name, xo in dict(add=266, addc=10, adde=138, subf=40, subfc=8, subfe=136, mullw=235, divw=491, divwu=459).items():
    op(name, lambda xo=xo: x(31, 3, 4, 5, xo | bit() << 9, bit()))
for name, xo in dict(addme=234, addze=202, subfme=232, subfze=200, neg=104).items():
    op(name, lambda xo=xo: x(31, 3, 4, 0, xo | bit() << 9, bit()))
for name, xo in dict(mulhw=75, mulhwu=11).items():
    op(name, lambda xo=xo: x(31, 3, 4, 5, xo, bit()))
for name, xo in {"and": 28, "andc": 60, "or": 444, "orc": 412, "xor": 316, "nand": 476, "nor": 124, "eqv": 284, "slw": 24, "srw": 536,
                 "sraw": 792}.items():
    op(name, lambda xo=xo: x(31, 3, 4, 5, xo, bit()))
for name, xo in dict(cntlzw=26, extsb=954, extsh=922).items():
    op(name, lambda xo=xo: x(31, 3, 4, 0, xo, bit()))
op("srawi", lambda: x(31, 3, 4, rng.randrange(32), 824, bit()))
for name, o in {"addi": 14, "addic": 12, "addic.": 13, "addis": 15, "mulli": 7, "subfic": 8, "ori": 24, "oris": 25, "xori": 26, "xoris": 27,
                "andi.": 28, "andis.": 29}.items():
    op(name, lambda o=o: d(o, 3, 4, imm()))
for name, o in dict(rlwinm=21, rlwimi=20, rlwnm=23).items():
    op(name, lambda o=o: o << 26 | 3 << 21 | 4 << 16 | (5 if o == 23 else rng.randrange(32)) << 11 | rng.getrandbits(11))
op("cmpi", lambda: d(11, rng.randrange(8) << 2, 4, imm()))
op("cmpli", lambda: d(10, rng.randrange(8) << 2, 4, imm()))
op("cmp", lambda: x(31, rng.randrange(8) << 2, 4, 5, 0))
op("cmpl", lambda: x(31, rng.randrange(8) << 2, 4, 5, 32))
for name, xo in dict(crand=257, crandc=129, creqv=289, crnand=225, crnor=33, cror=449, crorc=417, crxor=193).items():
    op(name, lambda xo=xo: x(19, rng.randrange(32), rng.randrange(32), rng.randrange(32), xo))
op("mcrf", lambda: x(19, rng.randrange(8) << 2, rng.randrange(8) << 2, 0, 0))
op("mcrxr", lambda: x(31, rng.randrange(8) << 2, 0, 0, 512))
op("mfcr", lambda: x(31, 3, 0, 0, 19))
op("mtcrf", lambda: 31 << 26 | 3 << 21 | rng.getrandbits(8) << 12 | 144 << 1)

for o, suffix, kinds in ((63, "", (double,)), (59, "s", (single, double)), (4, "ps", (single,))):
    for fp in kinds:
        def fop(name, xo, a, b, c, o=o, suffix=suffix, fp=fp, kinds=kinds):
            full = ("ps_" + name if o == 4 else "f" + name + suffix) + ("/double" if len(kinds) > 1 and fp is double else "")
            op(full, lambda: x(o, 1, 2 * a, 3 * b, 4 * c << 5 | xo), fp)  # no Rc: it copies FPSCR bits, not kept up to date
        for name, xo in dict(add=21, sub=20, div=18).items():
            fop(name, xo, 1, 1, 0)
        fop("mul", 25, 1, 0, 1)
        for name, xo in dict(madd=29, msub=28, nmadd=31, nmsub=30).items():
            fop(name, xo, 1, 1, 1)
        if o != 63:
            fop("res" if o == 4 else "re", 24, 0, 1, 0)
        if o != 59:
            fop("rsqrte", 26, 0, 1, 0, fp=positive)
            fop("sel", 23, 1, 1, 1)
            for name, xo in dict(mr=72, neg=40, abs=264, nabs=136).items():
                op(("ps_" if o == 4 else "f") + name, lambda o=o, xo=xo: x(o, 1, 0, 3, xo), fp)
for name, xo in dict(frsp=12, fctiw=14, fctiwz=15).items():
    op(name, lambda xo=xo: x(63, 1, 0, 3, xo), double)
op("fcmpu", lambda: x(63, rng.randrange(8) << 2, 2, 3, 0), double)
op("fcmpo", lambda: x(63, rng.randrange(8) << 2, 2, 3, 32), double)
for name, xo in dict(sum0=10, sum1=11, madds0=14, madds1=15).items():
    op("ps_" + name, lambda xo=xo: x(4, 1, 2, 3, 4 << 5 | xo))
for name, xo in dict(muls0=12, muls1=13).items():
    op("ps_" + name, lambda xo=xo: x(4, 1, 2, 0, 4 << 5 | xo))
for name, xo in dict(merge00=528, merge01=560, merge10=592, merge11=624).items():
    op("ps_" + name, lambda xo=xo: x(4, 1, 2, 3, xo))
for name, xo in dict(cmpu0=0, cmpo0=32, cmpu1=64, cmpo1=96).items():
    op("ps_" + name, lambda xo=xo: x(4, rng.randrange(8) << 2, 2, 3, xo))

for name, o in dict(lbz=34, lhz=40, lha=42, lwz=32, lwzu=33, stb=38, sth=44, stw=36, stwu=37).items():
    op(name, lambda o=o: d(o, 3, 4, rng.randrange(9)), memory=True)
for name, xo in dict(lwbrx=534, lhbrx=790, stwbrx=662, sthbrx=918).items():
    op(name, lambda xo=xo: x(31, 3, 0, 4, xo), memory=True)
for name, o, reg in (("lfs", 48, 1), ("lfd", 50, 1), ("stfs", 52, 2), ("stfd", 54, 2)):
    op(name, lambda o=o, reg=reg: d(o, reg, 4, 4 * rng.randrange(3)), double, True)
op("stfiwx", lambda: x(31, 2, 0, 4, 983), double, True)
for name, o, reg in (("psq_l", 56, 1), ("psq_st", 60, 2)):
    op(name, lambda o=o, reg=reg: o << 26 | reg << 21 | 4 << 16 | bit() << 15 | 1 << 12 | 4 * rng.randrange(3), memory=True)


def gqr():
    def half():
        return rng.choice([0, 4, 5, 6, 7]) | rng.choice([0, 0, 1, 8, 31, 32, 33, 56, 63]) << 8
    return half() << 16 | half()


def cases(per_op):
    out = []
    for name, make, fp, memory in OPS:
        for k in range(per_op):
            a = OUTPUT + OUT_SIZE * len(out) + MEMORY if memory else integer()
            floats = [fp() for _ in range(6)]
            out.append(struct.pack(">8I6Q", make(), a, integer(), integer(), rng.getrandbits(3) << 29, rng.getrandbits(32), gqr(),
                                   4 * (k % 2), *floats) + rng.randbytes(16))  # FPSCR: non-IEEE mode, or not
    return out


# --- The program

def program(count):
    R_IN, R_OUT, T = 31, 30, 7
    load = [d(32, T, R_IN, 16), spr(467, T, 1), d(32, T, R_IN, 20), 31 << 26 | T << 21 | 0xFF << 12 | 144 << 1,
            d(32, T, R_IN, 24), spr(467, T, 913)]
    for k in range(4):
        load += [d(32, T, R_IN, 80 + 4 * k), d(36, T, R_OUT, MEMORY + 4 * k)]
    for reg in range(3):
        load += [d(50, 2 + reg, R_IN, 32 + 16 * reg), d(50, 10, R_IN, 40 + 16 * reg), x(4, 2 + reg, 2 + reg, 10, 528)]
    load += [x(4, 1, 11, 12, 528), d(50, 10, R_IN, 24), 63 << 26 | 0xFF << 17 | 10 << 11 | 711 << 1,
             d(32, 4, R_IN, 4), d(32, 5, R_IN, 8), d(32, 3, R_IN, 12), 0x4E800020]
    store = [d(36, 3, R_OUT, 0), d(36, 4, R_OUT, 4), x(31, T, 0, 0, 19), d(36, T, R_OUT, 8), spr(339, T, 1), d(36, T, R_OUT, 12),
             x(63, 10, 0, 0, 583), d(54, 10, R_OUT, 48), d(54, 1, R_OUT, 16), x(4, 10, 1, 1, 624), d(54, 10, R_OUT, 24), 0x4E800020]
    code = load + store

    def bl(target):  # word index in the routines
        code.append(18 << 26 | ((target - len(code)) * 4 & 0x03FFFFFC) | 1)

    def address(reg, value):
        code.extend([d(15, reg, 0, value >> 16), d(24, reg, reg, value)])

    entry = len(code)
    address(R_IN, DONE)
    code.extend([x(31, T, 0, 0, 83), d(24, T, T, 0x2000), x(31, T, 0, 0, 146), 0x4C00012C,  # floating point on
                 d(15, T, 0, 0xA000), spr(467, T, 920), 0x4C00012C,  # HID2: paired singles, quantised loads
                 d(50, 11, R_IN, 8), d(50, 12, R_IN, 16)])
    return code, entry, len(load), bl, address


def dol(records):
    code, entry, store, bl, address = program(len(records))
    for i, r in enumerate(records):
        address(31, INPUT + IN_SIZE * i)
        address(30, OUTPUT + OUT_SIZE * i)
        bl(0)
        code.append(struct.unpack(">I", r[:4])[0])
        bl(store)
    address(31, DONE)
    code.extend([d(14, 7, 0, 1), d(36, 7, 31, 0), 0x48000000])
    pad = lambda b: b + bytes(-len(b) % 32)  # noqa: E731
    sections = [(CODE, pad(struct.pack(f">{len(code)}I", *code))), (INPUT, pad(b"".join(records))),
                (DONE, pad(struct.pack(">2I2d", 0, 0, 1.5, -2.5)))]
    offsets, addresses, sizes, at = [0] * 18, [0] * 18, [0] * 18, 0x100
    for slot, (addr, data) in zip((0, 7, 8), sections):
        offsets[slot], addresses[slot], sizes[slot] = at, addr, len(data)
        at += len(data)
    header = struct.pack(">57I", *offsets, *addresses, *sizes, 0, 0, CODE + 4 * entry).ljust(0x100, b"\0")
    return header + b"".join(data for _, data in sections)


# --- Dolphin

class Gdb:
    def __init__(self, port):
        self.data = b""
        for _ in range(100):
            try:
                self.s = socket.create_connection(("127.0.0.1", port), timeout=20)
                return
            except OSError:
                time.sleep(0.2)
        raise SystemExit("Dolphin's debugging port did not open")

    def send(self, text):
        self.s.sendall(f"${text}#{sum(text.encode()) & 0xFF:02x}".encode())

    def reply(self):
        while not (packet := re.search(rb"\$([^#]*)#..", self.data)):
            self.data += self.s.recv(65536)
        self.data = self.data[packet.end():]
        self.s.sendall(b"+")
        return packet[1].decode()

    def read(self, addr, size):
        out = b""
        while len(out) < size:
            self.send(f"m{addr + len(out):x},{min(size - len(out), 1024):x}")
            while (answer := self.reply())[:1] in ("", "S", "T"):  # sent when the program halts
                pass
            out += bytes.fromhex(answer)
        return out


def run(image, count, core):
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "test.dol").write_bytes(image)
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        (tmp / "user" / "Config").mkdir(parents=True)
        (tmp / "user" / "Config" / "Dolphin.ini").write_text(
            f"[General]\nGDBPort = {port}\n[Core]\nCPUCore = {core}\nGFXBackend = Null\n[Interface]\nConfirmStop = False\n"
            "DebugModeEnabled = True\nUsePanicHandlers = False\n[Analytics]\nPermissionAsked = True\nEnabled = False\n[DSP]\nBackend = No Audio Output\n")
        proc = subprocess.Popen([DOLPHIN, "-u", tmp / "user", "-b", "-e", tmp / "test.dol"], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        try:
            gdb = Gdb(port)
            gdb.send("c")
            time.sleep(3)
            gdb.s.sendall(b"\x03")
            if gdb.read(DONE, 4) != b"\0\0\0\1":
                raise SystemExit("the program did not finish in Dolphin")
            return gdb.read(OUTPUT, count * OUT_SIZE)
        finally:
            proc.kill()
            proc.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--per-op", type=int, default=24)
    parser.add_argument("--jit", action="store_true", help="ask Dolphin's recompiler instead of its interpreter")
    parser.add_argument("--out", type=Path, default=ROOT / "tests" / "data" / "semantics.bin")
    args = parser.parse_args()
    records = cases(args.per_op)
    results = run(dol(records), len(records), 4 if args.jit else 0)
    args.out.parent.mkdir(exist_ok=True)
    args.out.write_bytes(b"".join(r + results[i * OUT_SIZE:(i + 1) * OUT_SIZE] for i, r in enumerate(records)))
    print(f"{len(records)} cases, {len(OPS)} instructions: {args.out}")


if __name__ == "__main__":
    main()
