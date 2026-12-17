"""Build ignored AOT reports for the reference run and the latest paired run."""
import argparse
import csv
import json
import shutil
from collections import Counter, defaultdict
from pathlib import Path
from statistics import median

from race_metrics import load, OUT


def rows(path):
    with path.open(encoding="utf8") as f:
        yield from csv.reader(f, delimiter="\t")


def dump(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf8")


def table(path, header, data):
    with path.open("w", encoding="utf8", newline="") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(header.split())
        w.writerows(data)


def summarize(folder, ghidra, prefix):
    folder.mkdir(parents=True, exist_ok=True)
    profile = OUT / (prefix + ".tsv")
    stats, _ = load(profile)
    if stats["crc"] != ["9B2E1255", "50A0F62F"] or stats["instructions"] or not stats.get("compiled_steps"):
        raise ValueError("Expected strict golden race")
    hits, hooks = {}, {}
    for row in rows(profile):
        if row[0] == "aot":
            hits[row[1]] = int(row[2])
        if row[0] == "hook":
            hooks[row[1]] = dict(name=row[5], attempts=int(row[2]), declined=int(row[3]),
                                 accepted=int(row[2])-int(row[3]), resumed=int(row[4]))
    if sum(hits.values()) != stats["compiled_steps"]:
        raise ValueError("AOT histogram mismatch")
    names = {a.upper(): n for a, n, *_ in rows(ghidra / "functions.tsv")}
    owners = defaultdict(set)
    for a, pc, *_ in rows(ghidra / "sites.tsv"):
        owners[pc.upper()].add(a.upper())
    totals, sites, groups = Counter(), Counter(), {}
    for pc, n in hits.items():
        keys = sorted(owners[pc])
        group = ("unmapped" if not keys else keys[0] if len(keys)==1 else "shared")
        groups[pc] = group
        totals[group] += n
        sites[group] += 1
    if len(names) != 1594 or set(totals)-set(names)-{"unmapped","shared"}:
        raise ValueError("Unexpected Ghidra function map")
    table(folder / "aot_hotspots.tsv", "pc aot_steps group owners",
          ((pc, hits[pc], groups[pc], ",".join(sorted(owners[pc])))
           for pc in sorted(hits, key=lambda x: (-hits[x], x))))
    table(folder / "aot_functions.tsv", "entry name distinct_sites aot_steps",
          ((key, names.get(key,key), sites[key], totals[key])
           for key in sorted([*names,"shared","unmapped"], key=lambda x: (-totals[x],x))))
    reasons, blocked, status, calls = Counter(), Counter(), Counter(), Counter()
    waits = []
    refusal_file = OUT / (prefix + "_refusals.tsv")
    with refusal_file.open(encoding="utf8") as f:
        for r in csv.DictReader(f, delimiter="\t"):
            pc = r["pc"]
            calls[pc] += 1
            status[r["status"]] += 1
            blocked[pc,r["caller_ra"],r["caller_pc_candidate"],r["reason"]] += 1
            if r["name"] == "PadWait":
                reasons[r["reason"]] += 1
                if r["status"] == "ra_seen":
                    waits.append(int(r["aot_until_ra"]))
    if sum(calls.values()) != stats["declined"] or any(
            calls[k] != v["declined"] for k,v in hooks.items()):
        raise ValueError("Incomplete refusal capture")
    for pc, entry in hooks.items():
        entry["owners"] = sorted(owners[pc])
        entry["aot_at_entry"] = hits.get(pc,0)
    dump(folder / "native_dependencies.json",dict(
        semantics="First subsequent visit to return address. RA-8 is a candidate, not a proven call edge. Nested costs overlap.",
        status=status, edges=[dict(entry=e, return_pc=ra, caller_candidate=cc,
        candidate_functions=sorted(owners[cc]), guard=g, refusals=n)
        for (e,ra,cc,g),n in blocked.most_common()]))
    dump(folder / "native_coverage.json", dict(frames=5600, aot_steps=sum(hits.values()),
        aot_sites=len(hits), shared_sites=sites["shared"], unmapped_sites=sites["unmapped"],
        pad_wait_tail_steps=sum(n for pc,n in hits.items() if "8009AC2C"<=pc<"8009ACB4"),
        pad_wait_guards=reasons, pad_wait_until_ra=dict(min=min(waits),median=median(waits),
        mean=sum(waits)/len(waits),max=max(waits)) if waits else None,
        hooks=hooks, note="Entry acceptance does not imply full function coverage."))
    if refusal_file != folder/"native_refusals.tsv":
        shutil.copyfile(refusal_file,folder/"native_refusals.tsv")
    shutil.copyfile(OUT/(prefix+"_hardware.tsv"),folder/"hardware_dependencies.tsv")
    fields = [
        ("completion_gp",0x530,1,False,1,"completion flag","boolean"),
        ("completion_stack",24,4,False,4,"saved link","byte address"),
        ("watchdog_stack",24,4,False,4,"saved link","byte address"),
        ("stream_stack",28,4,False,4,"saved link","byte address"),
        ("stream",0x440,4,False,4,"read sector","2048 bytes"),
        ("stream",0x444,4,False,4,"offset","bytes"),
        ("stream",0x448,4,False,4,"buffer end sector","2048 bytes"),
        ("cd_status_stack",40,4,False,4,"saved link","byte address"),
        ("terrain_stack",124,4,False,4,"saved link","byte address"),
        ("response_object",0x33a,2,False,2,"response flags","bit mask"),
        ("response_object",0x2dc,2,True,2,"selected response value",None),
        ("response_object",0x63a,1,False,1,"selector array","four bytes"),
        ("response_object",0x63e,1,False,1,"selector history","four bytes"),
        ("pad_context",60,4,False,4,"guest pointer to byte buffer","byte address"),
        ("pad_context",68,1,False,1,"buffer index, 255 suppresses store","bytes"),
        ("pad_context",69,1,False,1,"wrapping counter","one per completion"),
        ("pad_context",232,1,False,1,"byte tested by serial path",None),
        ("pad_stack",32,4,False,4,"saved return address","byte address"),
        ("mesh_stack",36,4,False,4,"saved return address","byte address"),
        ("sector_stack",56,4,False,4,"saved return address","byte address"),
        ("object_visibility_stack",164,4,False,4,"saved return address","byte address"),
        ("object_effects_stack",164,4,False,4,"saved return address","byte address"),
        ("object_dispatch_stack",172,4,False,4,"saved return address","byte address"),
        ("sprite_stack",32,4,False,4,"saved return address","byte address"),
        ("status_stack",40,4,False,4,"saved return address","byte address"),
        ("cd_command_stack",52,4,False,4,"saved return address","byte address"),
        ("response_stack",220,4,False,4,"saved return address","byte address"),
        ("timer2",0,2,False,2,"counter","timer ticks"),
        ("timer2",4,2,False,2,"mode, bit 9 selects divider","bit mask"),
        ("timer2",8,2,False,2,"target","timer ticks")]
    dump(folder/"memory_structures.json",dict(scope="Observed fields and saved links. Offsets and widths in bytes.",
        fields=[dict(base=b,offset=o,size=w,signed=s,alignment=a,meaning=m,scale=k)
                for b,o,w,s,a,m,k in fields]))
    print(prefix, len(hits),sum(hits.values()),sites["shared"],sites["unmapped"],status,reasons)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ghidra",type=Path)
    parser.add_argument("prefix")
    parser.add_argument("--reference",action="store_true")
    args=parser.parse_args()
    if not args.prefix.isidentifier():
        parser.error("Use a simple local run name")
    summarize(OUT/"before_pad" if args.reference else OUT,args.ghidra,args.prefix)
