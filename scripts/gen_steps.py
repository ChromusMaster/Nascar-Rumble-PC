#!/usr/bin/env python3
"""Regenerate src/native/step_ranges.c: the code ranges that the
instruction-level models cover (see src/native/step.h).

Coverage: every routine range registered by the native race code
(game_geometry.c), the routines that only the models run (MODEL_ONLY)
plus the functions they call,
transitively, within the executable's code. The file holds only addresses
and CRC32 values; the engine decodes the instructions from the user's own
disc at run time.

Input: --ram, a 2 MB RAM image taken during play with the user's own disc
(nrengine_headless --ram-at N). Keep it local.

Check the result with: nr_step_check RAM.bin
"""
import argparse
import re
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEXT = (0x80010000, 0x800AF800)  # the executable's code
# Routines run only by the instruction models: (address, bytes).
# ObjectVisibility, ObjectDispatch, ObjectEffects, SubdivideFace, SectorFaces.
MODEL_ONLY = [(0x8003B8C4, 1180), (0x80038208, 1480), (0x80039E80, 2644),
              (0x80062970, 1136), (0x80062DE0, 1180)]
# Race paths: TerrainSides, CdStatusCheck, ResponseHistory, CompletionWait,
# Watchdog, TerrainPair, ResponseSelector, StreamDistance, ResponseBytes,
# SerialTimeout, CdCommand (3), TerrainEdges, Endpoints (2), ResponseLimit,
# ProjectScaledLoop, TextLookup, SpritePacket, DitherGroup, DiscTransfer, Pad.
MODEL_ONLY += [(0x80065B84, 204), (0x8009E1F0, 1380), (0x80059510, 28), (0x8001CA10, 16),
               (0x800A3F64, 324), (0x80065B18, 108), (0x800584D0, 176), (0x80098A80, 200),
               (0x8009E5E4, 24), (0x8009B7CC, 160), (0x8009EEB0, 76), (0x8009EF64, 28),
               (0x8009F010, 32), (0x80065A08, 920), (0x80076BC8, 200), (0x80076D10, 120),
               (0x80058AC0, 384), (0x80016190, 208), (0x80090984, 260), (0x800447B8, 396),
               (0x80094510, 2240), (0x8009FD20, 256), (0x8009AB20, 636)]
# The cars: the update of all of them once per frame (steering, engine, springs,
# walls, ground, contact between cars) and what the two kinds of car, the
# player's and the computer's, answer to the game's messages. Everything they
# call comes with them.
MODEL_ONLY += [(0x80030CAC, 728), (0x80030F84, 936), (0x80060190, 944), (0x8002C894, 424)]


def routine_ranges():
    """[start, end) of every registered native routine."""
    out = []
    geo = (ROOT / "src/native/game_geometry.c").read_text(encoding="utf-8")
    geo = geo[geo.index("void nr_register_geometry_trials"):]
    out += [(int(a, 16), int(n)) for a, n in
            re.findall(r'\{0x([0-9a-f]+)u, (\d+), 0x[0-9a-f]+u, \w+, "[^"]+"\}', geo)]
    out += [(int(a, 16), int(n)) for a, n in
            re.findall(r'crc32\(0, psx_ram_ptr\(p, 0x([0-9a-f]+)u\), (\d+)\)', geo)]
    out += MODEL_ONLY
    return [(a, a + n) for a, n in out]


class Code:
    def __init__(self, ram):
        self.ram = ram

    def word(self, a):
        o = a & 0x1FFFFF
        return int.from_bytes(self.ram[o:o + 4], "little")

    def flow(self, a):
        w = self.word(a)
        op = w >> 26
        if op in (2, 3):
            return ("jal" if op == 3 else "j"), ((a + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2)
        if op in (1, 4, 5, 6, 7):
            off = w & 0xFFFF
            off -= (off & 0x8000) << 1
            return "b", a + 4 + (off << 2)
        if op == 0 and (w & 63) == 8:
            return "jr", (w >> 21) & 31
        return None

    def function(self, entry, limit=0x4000):
        """From entry to the 'jr ra' (and its delay slot) past every forward branch."""
        a, far, calls = entry, entry, set()
        while a < entry + limit:
            f = self.flow(a)
            if f:
                kind, t = f
                if kind == "jal":
                    calls.add(t)
                elif kind in ("b", "j") and far < t < entry + limit:
                    far = t
                elif kind == "jr" and t == 31 and a >= far:
                    return (entry, a + 8), calls
            a += 4
        return (entry, a), calls


def coverage(code):
    cov = routine_ranges()
    inside = lambda x: any(s <= x < e for s, e in cov)
    todo = [f[1] for s, e in list(cov) for a in range(s, e, 4)
            if (f := code.flow(a)) and f[0] == "jal"]
    seen = set()
    while todo:
        c = todo.pop()
        if c in seen or inside(c) or not TEXT[0] <= c < TEXT[1]:
            continue
        seen.add(c)
        rng, calls = code.function(c)
        cov.append(rng)
        todo += list(calls)
    cov.sort()
    merged = []
    for s, e in cov:
        if merged and s <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], e)
        else:
            merged.append([s, e])
    return [(s, e) for s, e in merged if TEXT[0] <= s and e <= TEXT[1]]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ram", required=True)
    args = ap.parse_args()
    ram = Path(args.ram).read_bytes()
    if len(ram) != 2 * 1024 * 1024:
        raise SystemExit("expected a 2 MB RAM image")
    ranges = coverage(Code(ram))
    rows = [f"    {{0x{s:08x}u, 0x{e:08x}u, 0x{zlib.crc32(ram[s & 0x1FFFFF:e & 0x1FFFFF]) & 0xFFFFFFFF:08x}u}},"
            for s, e in ranges]
    body = f"""/* Code covered by the instruction-level models (see step.h): the native
 * race routines and the functions they call. Addresses and CRC32 values of
 * the reference executable only; regenerate with scripts/gen_steps.py. */
#include "step.h"

const nr_step_range nr_step_ranges[] = {{
{chr(10).join(rows)}
}};

const unsigned nr_step_range_count = NR_ARRAY_COUNT(nr_step_ranges);
"""
    (ROOT / "src/native/step_ranges.c").write_text(body, encoding="utf-8", newline="\r\n")
    total = sum((e - s) // 4 for s, e in ranges)
    print(f"{total} instructions in {len(ranges)} ranges")


if __name__ == "__main__":
    main()
