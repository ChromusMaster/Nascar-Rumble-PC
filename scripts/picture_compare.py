#!/usr/bin/env python3
"""The same pictures of the game from this engine and from DuckStation.

    python scripts/picture_compare.py scenes --disc GAME.cue --emulator duckstation-qt-....exe --bios DIR --out FOLDER
    python scripts/picture_compare.py shoot  --disc ... --emulator ... --bios ... --out FOLDER NAME [Section.Key=Value...]

`scenes` brings both to the same places with ref_compare.py (the same seed, the
same steps, so the same race on both) and keeps them there: a save state of
DuckStation (NAME.sav) and a snapshot of this engine (NAME.nrs, for
nr_render_check and --load-state).
`shoot` starts DuckStation from each of them with the settings given and takes
its pictures (NAME/scene_N.png, one per field). `films` does the same with the
films at the start, by the clock.

The files hold the game's memory and pictures: keep FOLDER on your computer.
Windows only, like the recordings of ref_compare.py."""
import argparse
import glob
import os
import shutil
import sys
import tempfile
import time

import ref_compare as R

KEYS = {'Hotkeys': {'SaveGameState1': 'Keyboard/F7', 'LoadGameState1': 'Keyboard/F6', 'Screenshot': 'Keyboard/F8'}, 'Main': {'CompressSaveStates': 'false'},
        'Display': {'ScreenshotMode': 'InternalResolution', 'ShowOSDMessages': 'false'}}
FIELD = 0x8001DCD4          # called with every field, before anything of the next picture is drawn
LAST = 6                    # steps with the accelerator alone
# name: menu line, locale, track, steps driven
RACES = {'canyon': (0, 0, 0, 240), 'night': (0, 1, 0, 200), 'farm': (0, 2, 1, 200), 'beach': (0, 3, 0, 200), 'hill': (0, 4, 1, 220)}
STILLS = {'main': 100, 'vehicle': 1200}     # screens of the menus


def merged(more):
    d = {k: dict(v) for k, v in KEYS.items()}
    for k, v in more.items():
        d.setdefault(k, {}).update(v)
    return d


def wait_file(pattern, old=(), seconds=20):
    """the new file, once it is written to its end"""
    t, size = time.time(), {}
    while time.time() - t < seconds:
        for f in glob.glob(pattern):
            if f in old:
                continue
            try:
                with open(f, 'rb') as h:
                    n = len(h.read())
            except OSError:
                continue
            if n and size.get(f) == n:
                return f
            size[f] = n
        time.sleep(0.1)
    raise SystemExit('nothing came: ' + pattern)


def keep(o, duck, ref, own, name):
    """both stopped at the same place: a save state and a snapshot"""
    folder = os.path.join(o.work, 'savestates')
    old = glob.glob(os.path.join(folder, '*.sav'))
    for f in old:
        os.remove(f)
    duck.key(0x76, 0x41)
    shutil.copyfile(wait_file(os.path.join(folder, '*.sav')), os.path.join(o.out, name + '.sav'))
    file = os.path.join(o.out, name + '.nrs').replace('\\', '/')
    if own.g.ask('qRcmd,' + ('save ' + file).encode().hex()) != 'OK':
        raise SystemExit('no snapshot ' + file)
    with open(os.path.join(o.out, name + '.txt'), 'w') as f:
        f.write(str(ref.fields()))
    print('  kept', name, flush=True)


def scenes(o):
    for name, place in STILLS.items():
        if not o.only or name in o.only:
            still(o, name, place)
    for name, (line, locale, track, steps) in RACES.items():
        if o.only and name not in o.only:
            continue
        o.work = tempfile.mkdtemp(prefix='nr_ref_')
        R.DuckStation.more = merged({})
        ref, own, duck = R.machines(o, o.work)
        try:
            R.both(lambda m: R.menu(m, line, False, locale, track), ref, own)
            s = R.Lockstep(ref, own, R.Report())
            for k in range(steps):
                s.next()
            for k in range(LAST):                   # the last ones with the accelerator alone
                s.next(buttons=[R.BUTTON['cross'], 0])
            print(name, 'the same' if s.check() else 'NOT the same')
            keep(o, duck, ref, own, name)
        finally:
            R.both(lambda m: m.close(), ref, own)
            shutil.rmtree(o.work, ignore_errors=True)


def still(o, name, place):
    """a place without a race: a menu"""
    o.work = tempfile.mkdtemp(prefix='nr_ref_')
    R.DuckStation.more = merged({})
    ref, own, duck = R.machines(o, o.work)
    try:
        def go(m):
            for s in (100, 200, 1200):
                m.wait(s)
                if s == place:
                    break
                m.press('cross')
            m.run(90)
        R.both(go, ref, own)
        keep(o, duck, ref, own, name)
    finally:
        R.both(lambda m: m.close(), ref, own)
        shutil.rmtree(o.work, ignore_errors=True)


def settings(o):
    more = {}
    for a in o.what[1:]:
        k, v = a.split('=', 1)
        section, k = k.split('.', 1)
        more.setdefault(section, {})[k] = v
    return more


def shoot(o):
    more = settings(o)
    to = os.path.join(o.out, o.what[0])
    os.makedirs(to, exist_ok=True)
    for state in sorted(glob.glob(os.path.join(o.out, '*.sav'))):
        name = os.path.splitext(os.path.basename(state))[0]
        if o.only and name not in o.only:
            continue
        o.work = tempfile.mkdtemp(prefix='nr_ref_')
        duck = R.DuckStation(o, o.work, False, False, merged(more))
        try:
            m = R.Machine('reference', R.Gdb('127.0.0.1', o.port), duck.p.kill)
            # loaded while it stands still, so that nothing runs before the first stop
            for f in ('savestate_1.sav', 'SLUS-01068_1.sav'):       # slot 1 of every game and of this one
                shutil.copyfile(state, os.path.join(o.work, 'savestates', f))
            if name in RACES:
                at, want = 0x800AF748, 300 + 10 * (RACES[name][3] + LAST)      # the clock of the race
            else:
                at = 0x800AF714                                                # fields since the game waits for the player
                with open(os.path.splitext(state)[0] + '.txt') as f:
                    want = int(f.read())
            m.run(3)
            duck.key(0x75, 0x40)
            for _ in range(60):
                if m.u32(at) == want:
                    break
                time.sleep(0.1)
            else:
                raise SystemExit('the save state was not loaded')
            race = name in RACES
            m.buttons = [R.BUTTON['cross'] if race else 0, 0]
            if race:
                m.stop_at(R.STEP)
            m.stop_at(FIELD)
            t = m.u32(0x800AF748)
            shots = []
            k = 0
            while len(shots) < o.shots:
                pc = m.go()
                if pc == R.STEP:
                    k += 1
                    m.w32(0x800AF6E0, 10)
                    for a in (0x800AF748, 0x800AF738, 0x800AF718):
                        m.w32(a, t + 10 * k)
                elif pc == FIELD and (k >= o.steps or not race):
                    duck.key(0x77, 0x42)
                    shots.append(wait_file(os.path.join(o.work, 'screenshots', '*.png'), shots))
                    shutil.copyfile(shots[-1], os.path.join(to, '%s_%d.png' % (name, len(shots))))
            print(o.what[0], name, len(shots), flush=True)
        finally:
            duck.p.kill()
            shutil.rmtree(o.work, ignore_errors=True)


def films(o):
    """the films at the start, by the clock: a picture every 1.3 seconds"""
    more = settings(o)
    more.setdefault('Main', {})['EmulationSpeed'] = '1'
    more['Debug'] = {'EnableGDBServer': 'false'}
    to = os.path.join(o.out, o.what[0])
    os.makedirs(to, exist_ok=True)
    o.work = tempfile.mkdtemp(prefix='nr_ref_')
    duck = R.DuckStation(o, o.work, False, False, merged(more))
    try:
        t, seen = time.time(), []
        time.sleep(6)
        while time.time() - t < 45:
            duck.key(0x77, 0x42)
            time.sleep(1.3)
            for f in sorted(glob.glob(os.path.join(o.work, 'screenshots', '*.png'))):
                if f not in seen:
                    shutil.copyfile(f, os.path.join(to, 'film_%02d.png' % len(seen)))
                    seen.append(f)
        print(o.what[0], len(seen), 'pictures of the films')
    finally:
        duck.p.kill()
        shutil.rmtree(o.work, ignore_errors=True)


def main():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--disc', required=True)
    p.add_argument('--emulator', required=True)
    p.add_argument('--bios', required=True)
    p.add_argument('--out', required=True)
    p.add_argument('--only', action='append')
    p.add_argument('--nr-gdb', default=os.path.join(here, 'build', 'nr_gdb.exe'))
    p.add_argument('--port', type=int, default=2345)
    p.add_argument('--steps', type=int, default=8)
    p.add_argument('--shots', type=int, default=6)
    p.add_argument('command', choices=('scenes', 'shoot', 'films'))
    p.add_argument('what', nargs='*')
    o = p.parse_args()
    o.reference, o.trials, o.out = None, False, os.path.abspath(o.out)
    os.makedirs(o.out, exist_ok=True)
    dict(scenes=scenes, shoot=shoot, films=films)[o.command](o)


if __name__ == '__main__':
    sys.exit(main())
