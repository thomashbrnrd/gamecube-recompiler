#!/usr/bin/env python3
"""Extract the main DOL from a raw GameCube ISO and write an analysis report.

Usage:
    python3 tools/extract_dol.py "<path to game.iso>" [--out build] [--list-files]

Outputs (all git-ignored, see .gitignore):
    <out>/<GAMEID>.dol        the main executable
    <out>/dol_report.json     header, sections, FST summary, opcode statistics

The opcode counts are raw statistics over the DOL text sections, NOT a
disassembly: treat them as orders of magnitude, with some false positives.
Only raw .iso images are supported (not RVZ / NKit / CISO): convert them first.
"""
import argparse
import collections
import json
import os
import struct
import sys

GC_MAGIC = 0xC2339F3D


def parse_dol_header(d):
    tf = struct.unpack(">18I", d[0x00:0x48])
    ad = struct.unpack(">18I", d[0x48:0x90])
    sz = struct.unpack(">18I", d[0x90:0xD8])
    bss_addr, bss_size, entry = struct.unpack(">3I", d[0xD8:0xE4])
    sections = []
    for i in range(18):
        if sz[i]:
            sections.append({
                "kind": "text" if i < 7 else "data",
                "index": i if i < 7 else i - 7,
                "file_offset": tf[i],
                "address": ad[i],
                "size": sz[i],
            })
    dol_size = max(s["file_offset"] + s["size"] for s in sections)
    return sections, bss_addr, bss_size, entry, dol_size


def code_stats(dol, sections):
    words = []
    for s in sections:
        if s["kind"] == "text":
            seg = dol[s["file_offset"]:s["file_offset"] + s["size"]]
            words += struct.unpack(">%dI" % (len(seg) // 4), seg)

    def spr(w):
        return (((w >> 11) & 0x1F) << 5) | ((w >> 16) & 0x1F)

    return {
        "instruction_words": len(words),
        "mflr_r0": sum(1 for w in words if w == 0x7C0802A6),
        "blr": sum(1 for w in words if w == 0x4E800020),
        "bctr_bctrl": sum(1 for w in words if (w & 0xFFFFFFFE) == 0x4E800420),
        "paired_single_op4": sum(1 for w in words if (w >> 26) == 4),
        "psq_load_store": sum(1 for w in words if (w >> 26) in (56, 57, 60, 61)),
        "fp_arith_59_63": sum(1 for w in words if (w >> 26) in (59, 63)),
        "mtspr_gqr": sum(
            1 for w in words
            if (w >> 26) == 31 and ((w >> 1) & 0x3FF) == 467 and 912 <= spr(w) <= 919),
        "sc_likely_false_positive": sum(1 for w in words if w == 0x44000002),
    }


def parse_fst(fst):
    n = struct.unpack(">I", fst[8:12])[0]
    names_off = n * 12

    def name(o):
        end = fst.index(b"\0", names_off + o)
        return fst[names_off + o:end].decode("shift-jis", "replace")

    files = []
    dirstack = [(0, n, "")]
    for i in range(1, n):
        is_dir = fst[i * 12]
        name_off = struct.unpack(">I", b"\0" + fst[i * 12 + 1:i * 12 + 4])[0]
        a, b = struct.unpack(">II", fst[i * 12 + 4:i * 12 + 12])
        while dirstack and i >= dirstack[-1][1]:
            dirstack.pop()
        parent = dirstack[-1][2] if dirstack else ""
        nm = name(name_off)
        if is_dir:
            dirstack.append((i, b, parent + nm + "/"))
        else:
            files.append({"path": parent + nm, "offset": a, "size": b})
    return n, files


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso")
    ap.add_argument("--out", default="build")
    ap.add_argument("--list-files", action="store_true")
    args = ap.parse_args()

    with open(args.iso, "rb") as f:
        h = f.read(0x440)
        magic = struct.unpack(">I", h[0x1C:0x20])[0]
        if magic != GC_MAGIC:
            sys.exit("Not a raw GameCube ISO (GC magic missing). RVZ/NKit/CISO must be converted first.")
        game_id = h[0:6].decode("ascii", "replace")
        title = h[0x20:0x60].split(b"\0")[0].decode("ascii", "replace")
        dol_off, fst_off, fst_size, _ = struct.unpack(">IIII", h[0x420:0x430])

        f.seek(dol_off)
        hdr = f.read(0x100)
        sections, bss_addr, bss_size, entry, dol_size = parse_dol_header(hdr)
        f.seek(dol_off)
        dol = f.read(dol_size)

        f.seek(fst_off)
        n_entries, files = parse_fst(f.read(fst_size))

    os.makedirs(args.out, exist_ok=True)
    dol_path = os.path.join(args.out, game_id + ".dol")
    with open(dol_path, "wb") as o:
        o.write(dol)

    by_ext = collections.Counter()
    bytes_by_ext = collections.Counter()
    for x in files:
        e = os.path.splitext(x["path"])[1].lower()
        by_ext[e] += 1
        bytes_by_ext[e] += x["size"]
    exec_like = [x["path"] for x in files if x["path"].lower().endswith((".rel", ".dol", ".rso", ".sel"))]

    report = {
        "game_id": game_id,
        "title": title,
        "dol_offset_in_iso": dol_off,
        "dol_size": dol_size,
        "entry": entry,
        "bss": {"address": bss_addr, "size": bss_size},
        "sections": sections,
        "fst": {
            "entries": n_entries,
            "files": len(files),
            "files_by_extension": by_ext.most_common(),
            "bytes_by_extension": bytes_by_ext.most_common(),
            "executable_like_files": exec_like,
        },
        "code_stats": code_stats(dol, sections),
    }
    with open(os.path.join(args.out, "dol_report.json"), "w") as o:
        json.dump(report, o, indent=2)

    print(f"{game_id} - {title}")
    print(f"DOL: {dol_size} bytes -> {dol_path} (entry {entry:#010x})")
    print(f"FST: {len(files)} files; executable-like files besides the main DOL: {exec_like or 'none'}")
    for k, v in report["code_stats"].items():
        print(f"  {k}: {v}")
    if args.list_files:
        for x in files:
            print(x["path"])


if __name__ == "__main__":
    main()
