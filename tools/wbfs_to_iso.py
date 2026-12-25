#!/usr/bin/env python3
"""Unpacks a WBFS image into a plain ISO, which Dolphin can then convert to RVZ (the Wii format our port reads).

Usage: tools/wbfs_to_iso.py game.wbfs game.iso

Blocks the WBFS left out are holes in the ISO: it takes no more room than the WBFS.
"""

import struct
import sys

DISC_SIZE = 4699979776  # single layer


def main():
    source, target = sys.argv[1:]
    with open(source, "rb") as f, open(target, "xb") as out:
        magic, _, sector_shift, block_shift = struct.unpack(">4sIBB", f.read(10))
        if magic != b"WBFS":
            sys.exit("not a WBFS image")
        block = 1 << block_shift
        f.seek((1 << sector_shift) + 0x100)  # the first disc: a copy of its header, then where each block is
        count = -(-DISC_SIZE // block)
        for i, at in enumerate(struct.unpack(f">{count}H", f.read(2 * count))):
            if at:
                f.seek(at * block)
                out.seek(i * block)
                out.write(f.read(block))
        out.truncate(DISC_SIZE)


if __name__ == "__main__":
    main()
