"""Investigate observed PCs missing from the Ghidra site export, without modifying it."""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
from race_audit import rows, table, OUT, dump


def kernel(pc):
    for start, end, name in (
        (0x80, 0x90, "exception_vector"), (0xa0, 0xd0, "bios_dispatch"),
        (0xb00, 0xb80, "kernel_helpers"), (0x1000, 0x1100, "exception_handler"),
        (0x1100, 0x1a00, "service_A"), (0x1a00, 0x2600, "service_B"),
        (0x2600, 0x2c00, "service_C"), (0x3000, 0x300c, "service_B5B")):
        if start <= pc - 0x80000000 < end:
            return name


def inspect(ghidra, code_map, image, edges=None):
    data = image.read_bytes()
    words = {int(a, 16) | 0x80000000: int(b, 16)
             for a, b in (line.split() for line in code_map.read_text(encoding="ascii").splitlines())}
    sites = {int(r[1], 16) for r in rows(ghidra / "sites.tsv")}
    hits = {int(pc, 16): int(n) for pc, n, group, _ in rows(OUT / "aot_hotspots.tsv")
            if group == "unmapped"}
    if hits.keys() & sites:
        raise ValueError("Profile and map disagree")
    incoming = defaultdict(set)
    roots = set()
    links = defaultdict(set)
    # Only consider transfers whose source and destination were both observed.
    # Co-occurrence alone cannot establish that a branch was taken.
    for pc, word in words.items():
        op = word >> 26
        if op in (2, 3):
            target = ((pc+4) & 0xf0000000) | ((word & 0x3ffffff) << 2)
        elif op in (1, 4, 5, 6, 7):
            target = pc + 4 + 4 * (((word & 65535) ^ 32768) - 32768)
        else:
            continue
        if target in hits:
            incoming[target].add(pc)
            if op == 3:
                roots.add(target)
            elif pc in hits:
                links[pc].add(target)
    indirect = Counter()
    if edges:
        visits = Counter()
        for src, dst, link, count in list(rows(edges))[1:]:
            src, dst, link = (int(x, 16) for x in (src, dst, link))
            visits[dst] += int(count)
            # The previous AOT instruction is the delay slot for a linked
            # indirect call. Require both the instruction and its return PC.
            call = words.get(src - 4, 0)
            if (call & 0xfc1fffff) == 0x0000f809 and link == src + 4:
                roots.add(dst)
                incoming[dst].add(src - 4)
                indirect[dst] += int(count)
            elif src in hits and dst == src + 4:
                links[src].add(dst)
        if visits != {pc: n for pc, n in hits.items() if not kernel(pc)}:
            raise ValueError("Transition counts differ from the paired AOT profile")
        # Include the return site after a call, never the callee's body.
        for pc in hits:
            word = words[pc]
            if word >> 26 == 3 or (word & 0xfc1fffff) == 0x0000f809:
                links[pc].add(pc + 8)
    candidates = defaultdict(set)
    for root in roots:
        pending = [root]
        while pending:
            pc = pending.pop()
            if pc not in hits or root in candidates[pc] or pc in roots and root != pc:
                continue
            candidates[pc].add(root)
            pending.extend(links[pc])
            # Stop after the delay slot of a jump or return.
            prev = words.get(pc-4, 0)
            if prev >> 26 != 2 and (prev >> 26 or prev & 63 != 8):
                pending.append(pc+4)
    # Bracket short omissions inside a mapped function separately.
    owners = defaultdict(set)
    for entry, site, *_ in rows(ghidra / "sites.tsv"):
        owners[int(site,16)].add(int(entry,16))
    counts, steps, result = Counter(), Counter(), []
    for pc, n in sorted(hits.items()):
        category = kernel(pc)
        offset = pc - 0x80010000
        if not category:
            if offset < 0 or offset+4 > len(data):
                category = "outside_image"
            elif data[offset:offset+4] != words[pc].to_bytes(4, "little"):
                category = "changed_word"
            else:
                category = "image_candidate" if candidates[pc] else "image_unresolved"
                if edges and not candidates[pc]:
                    left = next((k for k in (pc-4,pc-8) if k in sites), None)
                    right = next((k for k in (pc+4,pc+8) if k in sites), None)
                    common = owners.get(left,set()) & owners.get(right,set())
                    if len(common) == 1 and all(k in hits for k in range(left+4,right,4)):
                        category = "interior_gap"
                        candidates[pc].update(common)
        counts[category] += 1
        steps[category] += n
        result.append((f"{pc:08X}", n, category,
                       ",".join(f"{x:08X}" for x in sorted(candidates[pc])),
                       ",".join(f"{x:08X}" for x in sorted(incoming[pc]))))
    table(OUT/"unmapped_sites.tsv","pc aot_steps evidence candidate_entries incoming_sources",result)
    summary = dict(distinct=len(hits), steps=sum(hits.values()), sites_by_category=counts,
                   steps_by_category=steps, direct_call_targets=[f"{x:08X}" for x in sorted(roots-set(indirect))],
                   indirect_visits={f"{x:08X}": n for x,n in sorted(indirect.items())})
    dump(OUT/"unmapped_summary.json",summary)
    print(summary)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("ghidra", type=Path)
    cli.add_argument("code_map", type=Path)
    cli.add_argument("image", type=Path)
    cli.add_argument("--edges", type=Path)
    args = cli.parse_args()
    inspect(args.ghidra, args.code_map, args.image, args.edges)
