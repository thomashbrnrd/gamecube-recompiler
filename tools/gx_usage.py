"""Static survey of how a GameCube DOL talks to the GPU FIFO (write-gather pipe at 0xCC008000)."""
import argparse
import json
import struct
from collections import Counter

WGPIPE_HI = 0xCC01  # lis rX, 0xCC01 ; then stores at -0x8000(rX) hit 0xCC008000


def text_sections(dol: bytes):
    offs = struct.unpack(">7I", dol[0x00:0x1C])
    addrs = struct.unpack(">7I", dol[0x48:0x64])
    sizes = struct.unpack(">7I", dol[0x90:0xAC])
    for o, a, s in zip(offs, addrs, sizes):
        if s:
            yield a, dol[o:o + s]


def function_starts(words):
    """Rough function boundaries: an address following blr or a stwu r1,-X(r1) prologue."""
    starts = set()
    for i, (addr, w) in enumerate(words):
        if (w & 0xFFFF0000) == 0x94210000 and (w & 0x8000):  # stwu r1, -N(r1)
            starts.add(addr)
    return sorted(starts)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("dol")
    p.add_argument("--json", help="write per-function counts here")
    args = p.parse_args()
    dol = open(args.dol, "rb").read()

    words = []
    for base, data in text_sections(dol):
        for i in range(0, len(data) - 3, 4):
            words.append((base + i, struct.unpack(">I", data[i:i + 4])[0]))

    starts = function_starts(words)
    import bisect

    def owner(addr):
        i = bisect.bisect_right(starts, addr) - 1
        return starts[i] if i >= 0 else 0

    lis_sites = []
    for addr, w in words:
        if (w >> 26) == 15 and ((w >> 16) & 0x1F) == 0 and (w & 0xFFFF) == WGPIPE_HI:
            lis_sites.append((addr, (w >> 21) & 0x1F))

    # Stores through a register loaded with 0xCC01xxxx, offset -0x8000, within the next 64 instructions.
    store_ops = {36: "stw", 38: "stb", 44: "sth", 52: "stfs", 54: "stfd"}
    by_func = Counter()
    kinds = Counter()
    index = {a: i for i, (a, _) in enumerate(words)}
    for addr, reg in lis_sites:
        i = index[addr]
        for j in range(i + 1, min(i + 64, len(words))):
            a, w = words[j]
            op = w >> 26
            if op in store_ops and ((w >> 16) & 0x1F) == reg and (w & 0xFFFF) == 0x8000:
                by_func[owner(a)] += 1
                kinds[store_ops[op]] += 1
            if w == 0x4E800020:  # blr
                break

    print(f"functions (prologue heuristic): {len(starts)}")
    print(f"'lis rX, 0xCC01' sites: {len(lis_sites)}")
    print(f"FIFO stores found: {sum(kinds.values())} {dict(kinds)}")
    print(f"functions writing the FIFO directly: {len(by_func)}")
    for f, n in by_func.most_common(15):
        print(f"  {f:#010x}  {n}")
    if args.json:
        json.dump({f"{f:#010x}": n for f, n in by_func.items()}, open(args.json, "w"), indent=1)


if __name__ == "__main__":
    main()
