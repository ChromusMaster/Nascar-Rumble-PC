"""Summarize nrengine_headless exact profiles. Run from the worktree root.

Pass a Ghidra export folder (functions.tsv and sites.tsv) and a race TSV.
Initialize once with --init ZERO.tsv STOCK.tsv RACE_INPUT.txt. Use identical
input, disc and settings on all runs. No disc assets go into this report.
"""
import argparse
import csv
import hashlib
import json
import subprocess
from collections import defaultdict
from pathlib import Path

OUT = Path('build/re_analysis')
GOLD = ['9B2E1255', '50A0F62F']
BASE = OUT / 'baseline_metrics.json'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def dump(path, data):
    path.write_text(json.dumps(data, indent=2) + '\n', encoding='utf8')


def load(path):
    with path.open(encoding='utf8') as stream:
        rows = csv.reader(stream, delimiter='\t')
        kind, count, boot, race, hooks = next(rows)
        hits, tracks, calls, denied, resumed = {}, {}, 0, 0, 0
        compiled, steps = {}, None
        native = []
        entries = 0
        for row in rows:
            if row[0] == 'pc':
                hits[row[1]] = int(row[2])
            elif row[0] == 'aot_total' and steps is None:
                steps = int(row[1])
            elif row[0] == 'aot' and row[1] not in compiled and int(row[2]) > 0:
                compiled[row[1]] = int(row[2])
            elif row[0] == 'track':
                tracks[row[1]] = int(row[2])
            elif row[0] in ('hook', 'observe'):
                entries += 1
                if row[0] == 'hook':
                    if int(row[2]) > int(row[3]):
                        native.append(row[1])
                    calls += int(row[2])
                    denied += int(row[3])
                    resumed += int(row[4])
            else:
                raise ValueError(row)
    if kind != 'race' or sum(hits.values()) != int(count) or int(hooks) != entries:
        raise ValueError(f'Incomplete profile: {path}')
    extra = {}
    if compiled or steps is not None:
        if not compiled or sum(compiled.values()) != steps or hits:
            raise ValueError(f'Invalid AOT profile: {path}')
        extra = dict(compiled_steps=steps, compiled_sites=len(compiled),
                     compiled_top20=sorted(compiled.items(), key=lambda item: -item[1])[:20])
    return dict(**extra, instructions=int(count), crc=[boot, race], registrations=entries,
                calls=calls, declined=denied, resumed=resumed,
                refusal_pct=100 * denied / calls if calls else None,
                track_sectors_read=tracks, native_entries=native), hits


def coverage(folder, ref, current, native, original):
    functions = {}
    sites = defaultdict(set)
    owners = defaultdict(list)
    with (folder / 'functions.tsv').open(encoding='utf-8') as stream:
        for addr, name, size in csv.reader(stream, delimiter='\t'):
            functions[addr.upper()] = name
    with (folder / 'sites.tsv').open(encoding='utf-8') as stream:
        for addr, pc, *_ in csv.reader(stream, delimiter='\t'):
            sites[addr.upper()].add(pc.upper())
            owners[pc.upper()].append(addr.upper())
    if set(sites) - functions.keys():
        raise ValueError('Inconsistent Ghidra maps')
    cold, partial, unknown, totals = [], [], [], {}
    cold_zero, native_only = [], []
    with (OUT / 'coverage.tsv').open('w', encoding='utf-8', newline='') as stream:
        writer = csv.writer(stream, delimiter='\t')
        writer.writerow(['entry', 'name', 'static_sites', 'stock_sites', 'remaining_mips', 'native_entry', 'zero_sites'])
        for addr, name in functions.items():
            pcs = sites[addr]
            seen = sum(pc in ref for pc in pcs)
            totals[addr] = sum(current.get(pc, 0) for pc in pcs)
            direct = bool(pcs & native)
            zero_seen = sum(pc in original for pc in pcs)
            if pcs and not zero_seen:
                cold_zero.append(addr)
            writer.writerow([addr, name, len(pcs), seen, totals[addr], int(direct), zero_seen])
            if not pcs:
                unknown.append(addr)
            elif not seen and direct:
                native_only.append(addr)
            elif not seen:
                cold.append(addr)
            elif seen < len(pcs):
                partial.append(addr)
    top = sorted(current, key=lambda pc: (-current[pc], pc))[:20]
    return dict(functions=len(functions), observed=len(functions)-len(cold)-len(unknown),
                partially_exercised=len(partial), cold_count=len(cold), cold=cold,
                native_only=native_only, cold_zero=cold_zero,
                cold_both=sorted(set(cold) & set(cold_zero)),
                without_sites=unknown, static_sites=len(owners),
                observed_sites=len(owners.keys() & ref.keys()),
                unmapped_dynamic_pcs=len(ref.keys()-owners.keys()),
                top20=[dict(pc=pc, hits=current[pc], functions=owners.get(pc, [])) for pc in top],
                top20_functions=sorted((item for item in totals.items() if item[1]), key=lambda x: -x[1])[:20])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ghidra', type=Path)
    parser.add_argument('current', type=Path)
    parser.add_argument('--init', nargs=3, type=Path, metavar=('ZERO', 'STOCK', 'INPUT'))
    parser.add_argument('--run', nargs=2, type=Path, metavar=('HEADLESS', 'DISC'))
    parser.add_argument('--aot-reference', type=Path, help='Matching interpreter capture for strict builds')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    if args.run:
        exe, disc = args.run
        if args.init or args.current.resolve().parent != OUT.resolve() or args.current.suffix != '.tsv':
            parser.error('--run requires an initialized baseline and a TSV in build/re_analysis')
        if args.current.name.lower() in ('zero.tsv', 'matched.tsv', 'coverage.tsv'):
            parser.error('Reserved output filename')
        script = OUT / 'race.txt'
        if digest(script) != json.loads(BASE.read_text(encoding='utf-8'))['input_sha256']:
            raise ValueError('Input script changed')
        subprocess.run([str(exe.resolve()), '--profile-race', str(args.current.resolve()),
                        '--input-script', str(script.resolve()), str(disc.resolve())],
                       cwd=OUT, check=True)
    current, hits = load(args.current)
    if 'compiled_steps' in current:
        if not args.aot_reference:
            parser.error('Strict AOT requires --aot-reference')
        reference, _ = load(args.aot_reference)
        expected = args.aot_reference.read_text(encoding='utf-8').splitlines()
        actual = args.current.read_text(encoding='utf-8').splitlines()
        if (reference['instructions'] != current['compiled_steps']
                or expected[0].split()[2:] != actual[0].split()[2:]
                or expected[1:] != [line.replace('aot\t', 'pc\t', 1) for line in actual[2:]]):
            raise ValueError('Compiled profile differs from the interpreter capture')
        current['reference_sha256'] = digest(args.aot_reference)
        print(f"Verified {current['compiled_steps']} compiled operations at {current['compiled_sites']} sites")
    if not current['calls'] or current['registrations'] <= 2:
        raise ValueError('Expected trial overrides in the current profile')
    if current['crc'] != GOLD:
        raise ValueError('Current profile failed golden CRCs')
    maps = {k: digest(args.ghidra / k) for k in ('functions.tsv', 'sites.tsv')}
    if args.init:
        if BASE.exists():
            raise ValueError('Existing baseline is immutable')
        zero_file, stock_file, script = args.init
        zero, original = load(zero_file)
        stock, ref = load(stock_file)
        if zero['registrations'] or stock['registrations'] != 2 or stock['crc'] != GOLD:
            raise ValueError('Invalid reference profiles')
        base = dict(frames=5600, executable='SLUS_010.68', input_sha256=digest(script),
                    maps=maps, zero_native=zero, golden_stock=stock,
                    zero_matches_golden=zero['crc'] == GOLD, golden_crc=GOLD,
                    stock_file=str(stock_file.resolve().relative_to(OUT.resolve())),
                    stock_sha256=digest(stock_file),
                    zero_file=str(zero_file.resolve().relative_to(OUT.resolve())),
                    zero_sha256=digest(zero_file))
        (OUT / 'race.txt').write_bytes(script.read_bytes())
    else:
        base = json.loads(BASE.read_text(encoding='utf-8'))
        stock_file = OUT / base['stock_file']
        if digest(stock_file) != base['stock_sha256'] or maps != base['maps']:
            raise ValueError('Reference or function map changed')
        stock, ref = load(stock_file)
        zero_file = OUT / base['zero_file']
        if digest(zero_file) != base['zero_sha256']:
            raise ValueError('Zero-native profile changed')
        _, original = load(zero_file)
    raw = 100 * current['instructions'] / base['zero_native']['instructions']
    matched = 100 * current['instructions'] / stock['instructions']
    report = dict(current=current, raw_remaining_pct=raw, raw_reduction_pct=100-raw,
                  zero_matches_golden=base['zero_matches_golden'],
                  golden_remaining_pct=matched, golden_reduction_pct=100-matched,
                  coverage_reference='golden_stock_with_native_entries',
                  unread_tracks=[k for k, v in current['track_sectors_read'].items() if not v],
                  **coverage(args.ghidra, ref, hits, set(stock['native_entries']), original))
    # These sites reference UI strings in the verified US executable.
    # A cold prompt alone is insufficient to classify a whole mode.
    probes = {
        'controller warning': '80026E5C',
        'resume replay A': '80026FE0',
        'resume replay B': '80027CC8',
        'quit race prompt': '800283A4',
        'race results': '80028A9C',
        'power-up results label': '80028B74',
        'restart race prompt': '80029520',
    }
    report['ui_probes'] = {label: dict(pc=pc, stock=ref.get(pc, 0),
                                      zero=original.get(pc, 0), current=hits.get(pc, 0))
                           for label, pc in probes.items()}
    report['unverified_modes'] = ['championship', 'two-player', 'individual power-ups']
    if 'compiled_steps' in current:
        report['execution_mode'] = 'strict_aot'
        report['pre_translation_steps'] = current['compiled_steps'] + current['instructions']
        report['reduction_before_aot_pct'] = 100 - 100 * report['pre_translation_steps'] / stock['instructions']
        report['manual_90_remaining_steps'] = max(0, report['pre_translation_steps'] - stock['instructions'] // 10)
        report['raw_reduction_before_aot_pct'] = 100 - 100 * report['pre_translation_steps'] / base['zero_native']['instructions']
    report['top20_hits'] = sum(item['hits'] for item in report['top20'])
    if args.init:
        dump(BASE, base)
    dump(OUT / 'progress.json', report)
    with (OUT / 'hotspots.tsv').open('w', encoding='utf-8', newline='') as stream:
        writer = csv.writer(stream, delimiter='\t')
        writer.writerow(['pc', 'instructions', 'function_entries'])
        for item in report['top20']:
            writer.writerow([item['pc'], item['hits'], ','.join(item['functions'])])
    with (OUT / 'cold_code.tsv').open('w', encoding='utf-8', newline='') as stream:
        writer = csv.writer(stream, delimiter='\t')
        writer.writerow(['kind', 'identifier', 'evidence'])
        for addr in report['cold']:
            writer.writerow(['function', addr, 'absent in both' if addr in report['cold_both']
                             else 'absent in stock only'])
        for label, probe in report['ui_probes'].items():
            if not any(probe[k] for k in ('stock', 'zero', 'current')):
                writer.writerow(['UI reference', probe['pc'], label])
        for name in report['unread_tracks']:
            writer.writerow(['track', name, 'no sectors read'])
        for mode in report['unverified_modes']:
            writer.writerow(['mode', mode, 'no verified mode-specific probe'])
    print(f'MIPS reduction vs zero: {100-raw:.4f}% (same CRC: {base["zero_matches_golden"]})')
    print(f'Golden stock reduction: {100-matched:.4f}% remaining: {matched:.4f}%')
    print(f'Refusal rate: {current["refusal_pct"]}%')
    print(f'Functions: {report["observed"]}/{report["functions"]}, cold: {report["cold_count"]}')
    for item in report['top20']:
        print(item['pc'], item['hits'], *item['functions'])


if __name__ == '__main__':
    main()
