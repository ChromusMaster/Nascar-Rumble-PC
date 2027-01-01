#!/usr/bin/env python3
"""The same race on this engine and on another emulator, step by step.

    python scripts/ref_compare.py --disc GAME.cue --emulator duckstation-qt-....exe --bios DIR [--trials] [case...]

Both are driven the same way, over the GDB remote protocol: this engine through
build/nr_gdb, the reference through the GDB server it has (DuckStation is started
with a data folder of its own, its interpreter, its software renderer and the
console's BIOS in DIR; your settings, saves and memory cards are not touched).
--reference HOST:PORT uses an emulator that runs already, with the game loaded
and stopped at its start (any that answers g, m, M, Z0 and c).

Cases:
  code       the game's program in the memory after the menus came up; the profile
             of a new game
  race       a Single Race of six cars, driven: every step of the game (1/30 s),
             the records of the racers, the cars, the other things on the track
             and the random numbers have to be the same bytes
  timetrial  the same alone on the track
  split      the same with two players
  dualshock  a DualShock in port 1: what the game makes of it, steering with the
             stick and the D-pad, the motors
  tracks     300 steps of a race on each of the 21 tracks (about 12 minutes; --track
             0.1 for one: locale and track from 0 on)
  cup        the Gold Rush championship: places, times, points, trophies, records
             and everything that is unlocked (800B7135 to 800B7158)
  audio      the music of the main menu, the two recordings laid over each other
             (needs numpy)

What is not the same on two machines is made the same: the seed of the game's
random numbers, and the time each step takes, which the game measures with the
console's timer (ten ticks of 1/300 s here). Nothing of the game is written to
disk but for the recordings, which are deleted at the end: they are the game's.
Needs Python 3.8 and nothing else; on Windows the emulator gets a desktop of its
own, so no window appears."""
import argparse
import configparser
import math
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib

PAD_READ = 0x8001DB98       # the game takes the buttons of controller s1 from 800B0528 + 36 * s1
PAD_BUFFER = 0x800B0528
STICK_READ = 0x8001D1AC     # the game has a stick of controller s0 (s1: 0 left, 1 right) in the words at s2 and s3
STEP = 0x80026CF8           # the length of the step is final in 800AF6E0
SEED = 0x80018264           # next random number; called from 80018318 right after the seed was set
CODE = (0x80010030, 0x800AA590)
BUTTON = dict(start=8, up=16, right=32, down=64, left=128, l2=256, r2=512, l1=1024, r1=2048, triangle=4096, circle=8192, cross=16384, square=32768)


class Gdb:
    def __init__(self, host, port, wait=60):
        t = time.time()
        while True:
            try:
                self.s = socket.create_connection((host, port), 2)
                break
            except OSError:
                if time.time() - t > wait:
                    raise SystemExit('nothing answers on %s:%d' % (host, port))
                time.sleep(0.3)
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.s.settimeout(60)
        self.b = b''

    def send(self, text):
        d = text.encode()
        self.s.sendall(b'$' + d + b'#%02x' % (sum(d) & 255))

    def answer(self):
        while True:
            i = self.b.find(b'$')
            j = self.b.find(b'#', i) if i >= 0 else -1
            if j >= 0 and len(self.b) >= j + 3:
                p, self.b = self.b[i + 1:j], self.b[j + 3:]
                self.s.sendall(b'+')
                return p.decode('latin1')
            d = self.s.recv(1 << 20)
            if not d:
                raise EOFError('the connection ended')
            self.b += d

    def ask(self, text):
        self.send(text)
        return self.answer()


class Machine:
    """one of the two; n counts how often the game read controller 1"""

    def __init__(self, name, gdb, close):
        self.name, self.g, self.close = name, gdb, close
        self.buttons, self.n, self.seeds = [0, 0], 0, 0
        self.stick = None           # left stick of a DualShock in port 1, None: a digital pad
        self.sent, self.raw = b'', b''     # what the controller in port 1 was given, and what it answered itself
        self.g.ask('?')
        self.stop_at(PAD_READ)
        self.stop_at(SEED)

    def stop_at(self, addr, on=True):
        if self.g.ask('%s0,%08x,4' % ('Z' if on else 'z', addr)) != 'OK':
            raise SystemExit('%s: no breakpoint at %08X' % (self.name, addr))

    def read(self, addr, n):
        out = b''
        while n:
            k = min(n, 0x1800)
            r = self.g.ask('m%x,%x' % (addr, k))
            if len(r) != 2 * k:
                raise SystemExit('%s: cannot read %08X (%s)' % (self.name, addr, r[:20]))
            out += bytes.fromhex(r)
            addr, n = addr + k, n - k
        return out

    def write(self, addr, data):
        if self.g.ask('M%x,%x:%s' % (addr, len(data), data.hex())) != 'OK':
            raise SystemExit('%s: cannot write %08X' % (self.name, addr))

    def u8(self, a): return self.read(a, 1)[0]
    def u16(self, a): return struct.unpack('<H', self.read(a, 2))[0]
    def u32(self, a): return struct.unpack('<I', self.read(a, 4))[0]
    def w32(self, a, v): self.write(a, struct.pack('<I', v & 0xFFFFFFFF))

    def go(self):
        """on to the next stop; gives the game its buttons and its seed on the way"""
        r = self.g.ask('c')
        if r[:1] not in ('S', 'T'):
            raise SystemExit('%s: %s' % (self.name, r))
        x = struct.unpack('<38I', bytes.fromhex(self.g.ask('g')[:38 * 8].replace('x', '0')))
        pc = x[37]
        if pc == PAD_READ and x[17] < 2:
            self.n += x[17] == 0
            if self.stick and x[17] == 0:
                raw = self.read(PAD_BUFFER, 8)
                self.raw = self.raw if raw == self.sent else raw
            if x[17] == 0 or self.u8(PAD_BUFFER + 36) == 0:
                d = struct.pack('<BBH', 0, 0x41, ~self.buttons[x[17]] & 0xFFFF)
                if self.stick and x[17] == 0:
                    d = self.sent = d[:1] + b'\x73' + d[2:] + bytes((0x80, 0x80) + self.stick)
                self.write(PAD_BUFFER + 36 * x[17], d)
        elif pc == STICK_READ and self.stick and x[16] == 0 and x[17] == 0:
            self.w32(x[18], self.stick[0])
            self.w32(x[19], self.stick[1])
        elif pc == SEED and x[31] == 0x80018320 and x[17] == 1:
            self.w32(0x800AF0E4, 0x12345678)
            self.seeds += 1
        return pc

    def to(self, addr, most=20000):
        for _ in range(most):
            if self.go() == addr:
                return
        raise SystemExit('%s never came to %08X' % (self.name, addr))

    def run(self, reads):
        t = self.n + reads
        while self.n < t:
            self.go()

    def press(self, button, times=1, pad=0, hold=5):
        for _ in range(times):
            self.buttons[pad] = BUTTON[button]
            self.run(hold)
            self.buttons[pad] = 0
            self.run(2 * hold)

    def screen(self):
        r = self.u32(0x800AF950)
        v = struct.unpack('<h', self.read(r, 2))[0] if 0x80010000 <= r < 0x80200000 else 0
        return v if 100 <= v <= 2000 and v % 100 == 0 else 0

    def fields(self):
        """the game's own count of them: while it loads it reads the buttons all the time"""
        return self.u32(0x800AF714)

    def wait(self, screen, most=9000):
        k, t = 0, self.fields()
        while (self.fields() - t) & 0xFFFFFFFF < most:
            k = k + 1 if self.screen() == screen else 0
            if k >= 20:
                return
            self.run(1)
        raise SystemExit('%s: screen %d never came' % (self.name, screen))


def both(fn, *pair):
    """the same work on the two machines at once"""
    out, err = [None] * len(pair), []

    def one(i):
        try:
            out[i] = fn(pair[i])
        except BaseException as e:      # a SystemExit of a thread has to end the program
            err.append(e)
    t = [threading.Thread(target=one, args=(i,)) for i in range(len(pair))]
    for x in t:
        x.start()
    for x in t:
        x.join()
    if err:
        raise err[0]
    return out


# ------------------------------------------------------------- the two machines

SETTINGS = '''[Main]
SettingsVersion = 3
SetupWizardIncomplete = false
ConfirmPowerOff = false
PauseOnFocusLoss = false
InhibitScreensaver = false
EmulationSpeed = 0
SyncToHostRefreshRate = false
SaveStateOnExit = false
[AutoUpdater]
CheckAtStartup = false
[BIOS]
SearchDirectory = %(bios)s
PatchFastBoot = true
[CPU]
ExecutionMode = Interpreter
[GPU]
Renderer = Software
[Display]
VSync = false
[Audio]
Backend = Null
[Pad1]
Type = %(pad1)s
ForceAnalogOnReset = true
[Pad2]
Type = %(pad2)s
[MemoryCards]
Card1Type = None
Card2Type = None
[Cheevos]
Enabled = false
[Debug]
EnableGDBServer = true
GDBServerPort = %(port)d
[Hotkeys]
ToggleAudioCapture = Keyboard/F9
[MediaCapture]
Backend = MediaFoundation
AudioContainer = wav
AudioCodec = pcm
[Folders]
'''
FOLDERS = ('Cache', 'Cheats', 'Covers', 'GameSettings', 'GameIcons', 'InputProfiles', 'MemoryCards', 'Patches', 'SaveStates', 'Screenshots', 'Shaders',
           'Subchannels', 'Textures', 'UserResources', 'Videos')


class DuckStation:
    more = None         # settings for every one that is started (picture_compare.py)

    def __init__(self, o, work, pad2, shock, more=None):
        """more: other settings, {section: {name: value}}"""
        self.videos = os.path.join(work, 'videos')
        text = SETTINGS % dict(bios=os.path.abspath(o.bios), pad1='AnalogController' if shock else 'DigitalController', pad2='DigitalController' if pad2 else 'None', port=o.port)
        for f in FOLDERS:
            os.makedirs(os.path.join(work, f.lower()), exist_ok=True)
            text += '%s = %s\n' % (f, os.path.join(work, f.lower()))
        ini = configparser.RawConfigParser()
        ini.optionxform = str
        ini.read_string(text)
        for section, values in (more or self.more or {}).items():
            if not ini.has_section(section):
                ini.add_section(section)
            for k, v in values.items():
                ini.set(section, k, str(v))
        with open(os.path.join(work, 'settings.ini'), 'w') as f:
            ini.write(f)
        args = [o.emulator, '-batch', '-fastboot', '-nogui', '-dataroot', work] + ['--', os.path.abspath(o.disc)]
        self.desk = None
        if os.name == 'nt':
            import ctypes
            self.u = ctypes.WinDLL('user32', use_last_error=True)
            self.u.CreateDesktopW.restype = ctypes.c_void_p
            self.u.CreateDesktopW.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
            self.desk = self.u.CreateDesktopW('nr_ref_compare', None, None, 0, 0x10000000, None)
            self.p = self._start_hidden(ctypes, args, work)
        else:
            self.p = subprocess.Popen(args, cwd=work)

    def _start_hidden(self, C, args, work):
        k = C.WinDLL('kernel32', use_last_error=True)

        class Startup(C.Structure):
            _fields_ = [('cb', C.c_uint32), ('a', C.c_wchar_p), ('desktop', C.c_wchar_p), ('b', C.c_wchar_p), ('c', C.c_uint32 * 8), ('d', C.c_uint16 * 2),
                        ('e', C.c_void_p * 4)]

        class Info(C.Structure):
            _fields_ = [('process', C.c_void_p), ('thread', C.c_void_p), ('pid', C.c_uint32), ('tid', C.c_uint32)]
        s, i = Startup(), Info()
        s.cb, s.desktop = C.sizeof(s), 'nr_ref_compare'
        k.CreateProcessW.argtypes = [C.c_wchar_p, C.c_wchar_p, C.c_void_p, C.c_void_p, C.c_int, C.c_uint32, C.c_void_p, C.c_wchar_p, C.c_void_p, C.c_void_p]
        line = C.create_unicode_buffer(subprocess.list2cmdline(args))
        # below normal priority
        if not k.CreateProcessW(None, line, None, None, 0, 0x4000, None, work, C.byref(s), C.byref(i)):
            raise C.WinError(C.get_last_error())
        k.TerminateProcess.argtypes = [C.c_void_p, C.c_uint32]
        k.WaitForSingleObject.argtypes = [C.c_void_p, C.c_uint32]

        class Process:
            pid = i.pid

            @staticmethod
            def kill():
                k.TerminateProcess(i.process, 0)
                k.WaitForSingleObject(i.process, 10000)
        return Process

    def record(self):
        """starts or ends the recording of the sound: the key of it"""
        self.key(0x78, 0x43)

    def key(self, code, scan):
        """a key, sent to the window: hotkeys are the only way in from outside"""
        import ctypes as C
        u = self.u
        u.SetThreadDesktop.argtypes = [C.c_void_p]
        u.SetThreadDesktop(self.desk)
        call = C.WINFUNCTYPE(C.c_int, C.c_void_p, C.c_void_p)
        u.EnumDesktopWindows.argtypes = [C.c_void_p, call, C.c_void_p]
        u.PostMessageW.argtypes = [C.c_void_p, C.c_uint, C.c_size_t, C.c_ssize_t]
        u.GetWindowThreadProcessId.argtypes = u.IsWindowVisible.argtypes = None
        found = []

        def look(w, _):
            pid, name = C.c_uint32(), C.create_unicode_buffer(100)
            u.GetWindowThreadProcessId(C.c_void_p(w), C.byref(pid))
            u.GetClassNameW(C.c_void_p(w), name, 100)
            if pid.value == self.p.pid and 'QWindowIcon' in name.value:
                found.append(w)
            return 1
        u.EnumDesktopWindows(self.desk, call(look), None)
        for w in found:
            u.PostMessageW(w, 0x100, code, 1 | scan << 16)
            u.PostMessageW(w, 0x101, code, 0xC0000001 | scan << 16)


def machines(o, work, pad2=False, wav=None, shock=False):
    for _ in range(40):       # the port of the last one may still be in use
        s = socket.socket()
        busy = s.connect_ex(('127.0.0.1', o.port)) == 0 if not o.reference else False
        s.close()
        if not busy:
            break
        time.sleep(0.25)
    if o.reference:
        host, port = o.reference.split(':')
        duck, ref = None, Machine('reference', Gdb(host, int(port)), lambda: None)
    else:
        duck = DuckStation(o, work, pad2, shock)
        try:
            ref = Machine('reference', Gdb('127.0.0.1', o.port), duck.p.kill)
        except BaseException:
            duck.p.kill()
            raise
    args = [o.nr_gdb, '--port', str(o.port + 1), '--config', '', '--memcard1', '']
    args += (['--trials'] if o.trials else []) + (['--pad2'] if pad2 else []) + (['--pad1-type', 'dualshock'] if shock else []) + (['--wav', wav] if wav else [])
    q = subprocess.Popen(args, env=dict(os.environ, NR_DISC=os.path.abspath(o.disc)), stdout=subprocess.DEVNULL)

    def end():
        try:
            own.g.send('k')
            q.wait(20)
        except Exception:
            q.kill()
    own = Machine('NR Engine', Gdb('127.0.0.1', o.port + 1), end)
    return ref, own, duck


# ------------------------------------------------------------- what is compared

class Report:
    def __init__(self):
        self.bad = 0

    def same(self, what, a, b, show=True):
        if a == b:
            if show:
                print('  same    %s' % what, flush=True)
            return True
        self.bad += 1
        print('  DIFFERS %s' % what)
        if isinstance(a, bytes) and isinstance(b, bytes) and len(a) == len(b):
            at = [i for i in range(len(a)) if a[i] != b[i]]
            print('          %d of %d bytes, from +%X: %s, here %s' % (len(at), len(a), at[0], a[at[0]:at[0] + 16].hex(), b[at[0]:at[0] + 16].hex()))
        else:
            print('          %s, here %s' % (a, b))
        sys.stdout.flush()
        return False


def menu(m, line, two=False, locale=0, track=0):
    """from the start of the game to the loading of a track, the rest as offered: a race (0), championship (1), time trial (2)"""
    m.wait(100)
    if locale > 3:
        m.write(0x800B7135, bytes((1, 2, 1, 1, 1)))      # all locales and tracks open
    m.press('down', 1 if two else 0)
    m.press('cross')
    m.wait(200)
    m.press('down', line)
    m.press('cross')
    m.wait(1200)
    for _ in range(6):
        if m.screen() != 1200:
            break
        m.press('cross')
        if two and m.screen() == 1200:
            m.press('cross', 1, 1)
        m.run(40)
    m.wait(1300)
    for at, want, button in ((0x800B7194, locale, 'right'), (0x800B7195, track, 'down')):
        for _ in range(10):
            if line == 1 or m.u8(at) == want:
                break
            m.press(button)
            m.run(20)
    m.press('cross')
    m.run(40)
    if m.screen() == 1100:
        m.press('cross')


def to_race(m):
    m.stop_at(STEP)
    m.to(STEP)


def state(m):
    """everything that decides how the race goes on: name, address and bytes"""
    n = min(m.u32(0x800AF7CC), 6)
    d = {'random numbers': (0x800AFA40, m.read(0x800AFA40, 80))}
    for i, a in enumerate(struct.unpack('<%dI' % n, m.read(0x800B12C0, 4 * n))):
        d['racer in place %d' % (i + 1)] = a, m.read(a, 0x6AC)
    c = min(m.u32(0x800B5B00), 192)
    for a in struct.unpack('<%dI' % c, m.read(0x800B5B08, 4 * c)):
        r, k = m.read(a, 0xFC), 0
        name = 'object %X' % struct.unpack_from('<I', r, 12)[0]
        while name + (' (%d)' % k if k else '') in d:
            k += 1
        d[name + (' (%d)' % k if k else '')] = a, r
    return d


def moved(a, b):
    """a with the addresses of b: on some tracks things come and go while the
    race loads, by the time that takes, and the cars end up elsewhere in the
    memory. Two different addresses in the same word count as the same."""
    if a == b or len(a) != len(b):
        return a
    x, y = bytearray(a), struct.unpack('<%dI' % (len(b) // 4), b)
    for i, v in enumerate(struct.unpack('<%dI' % (len(a) // 4), a)):
        if v != y[i] and 0x80010000 <= v < 0x80200000 and 0x80010000 <= y[i] < 0x80200000:
            struct.pack_into('<I', x, 4 * i, y[i])
    return bytes(x)


def steer(m, player=0):
    """buttons towards the centre line of the track (play_drive in tests/play.c)"""
    car = m.u32(0x800B6188 + 0x40 * player)
    c = m.read(car, 0xD0)
    me = next((a for a in struct.unpack('<6I', m.read(0x800B12C0, 24)) if a and m.u32(a) == car), 0)
    line = m.u32(m.u32(0x800AF8D8) + 0x14)
    count, at = m.u32(line + 4), struct.unpack('<h', m.read(me + 0x318, 2))[0]
    to = struct.unpack('<3H', m.read(line + 0xC + 10 * ((max(at, 0) + 8) % count), 6))
    pos, rot = struct.unpack_from('<3i', c, 0x58), struct.unpack_from('<9i', c, 0x34)
    d = [to[i] * 32 - pos[i] for i in range(3)]
    side, ahead = sum(d[i] * rot[i] for i in range(3)), sum(d[i] * rot[6 + i] for i in range(3))
    b = BUTTON['cross']
    if abs(side) * 20 > ahead:
        b |= BUTTON['left' if side < 0 else 'right']
    if abs(side) * 5 > ahead * 4 and struct.unpack_from('<H', c, 0xCC)[0] > 60:
        b = b & ~BUTTON['cross'] | BUTTON['square']
    return b


class Lockstep:
    """both races at the same step, each step ten ticks long"""

    def __init__(self, ref, own, report):
        self.pair, self.report, self.step, self.equal = (ref, own), report, 0, 0
        self.start, self.unset = None, set()
        both(to_race, *self.pair)
        self.clock()

    def clock(self):
        def f(m):
            m.w32(0x800AF6E0, 10)
            for a in (0x800AF748, 0x800AF738, 0x800AF718):
                m.w32(a, 300 + 10 * self.step)
        both(f, *self.pair)

    def next(self, players=1, buttons=None):
        b = buttons or [steer(self.pair[1], k) for k in range(players)] + [0]
        for m in self.pair:
            m.buttons = b[:2]
        self.step += 1
        both(lambda m: m.to(STEP), *self.pair)
        self.clock()

    def check(self):
        a, b = both(state, *self.pair)
        at = {k: (a[k][0], b[k][0]) for k in a if k in b}
        a, b = ({k: v[1] for k, v in x.items()} for x in (a, b))
        raw, a = a, {k: moved(a[k], b.get(k, b'')) for k in a}
        if not self.step and a != raw:
            print('          (the two loaded the race to different addresses, which are not compared)')
            self.start = both(lambda m: b''.join(m.read(0x80000000 + k, 0x8000) for k in range(0, 0x200000, 0x8000)), *self.pair)
        if self.start:
            # bytes of a new thing that the game leaves as the memory was: other memory, other bytes
            for k, where in at.items():
                for i in range(len(a[k]) if a[k] != b[k] and len(a[k]) == len(b[k]) else 0):
                    if a[k][i] != b[k][i] and all(x[i] == s[(w & 0x1FFFFF) + i] for x, s, w in zip((a[k], b[k]), self.start, where)):
                        a[k] = a[k][:i] + b[k][i:i + 1] + a[k][i + 1:]
                        self.unset.add(i)
        bad = [k for k in a if a[k] != b.get(k)] + [k for k in b if k not in a]
        for k in bad[:4]:
            self.report.same('step %d: %s' % (self.step, k), a.get(k, b''), b.get(k, b''))
        self.equal += not bad
        self.crc = zlib.crc32(b''.join(b[k] for k in sorted(b)))
        return not bad


def case_code(o, r, work):
    ref, own, _ = machines(o, work)
    try:
        both(lambda m: m.wait(100), ref, own)
        a, b = both(lambda m: m.read(CODE[0], CODE[1] - CODE[0]), ref, own)
        r.same('the game\'s program in the memory (%d bytes)' % len(a), a, b)
        a, b = both(lambda m: m.read(0x800B7098, 0x800B8D17 - 0x800B7098), ref, own)
        # 18 bytes the game never writes
        skip = 0x800B7068 + (0xA53 - 0x200) + 0x20 - 0x800B7098
        r.same('the profile of a new game (%d bytes)' % len(a), a, b) if a == b else r.same('the profile of a new game, without what the game leaves unset', a[:skip], b[:skip])
    finally:
        both(lambda m: m.close(), ref, own)


def lap_race(o, r, work, line, steps, two=False, locale=0, track=0):
    ref, own, _ = machines(o, work, two)
    try:
        both(lambda m: menu(m, line, two, locale, track), ref, own)
        s = Lockstep(ref, own, r)
        a, b = both(lambda m: m.read(0x800AB7A0, 8) + m.read(0x800B0E40, 49), ref, own)
        r.same('the grid: %s, %d racer(s)' % (b[:7].decode('latin1').strip('\0'), b[8]), a, b)
        t = time.time()
        for k in range(steps):
            if not s.check():
                break
            s.next(2 if two else 1)
        if s.unset:
            print('          (not compared: %d bytes of new objects that the game never sets, +%s)' % (len(s.unset), ' +'.join('%X' % i for i in sorted(s.unset))))
        car = own.u32(0x800B6188)
        r.same('%d steps of the race (%.0f s) with every racer, object and random number; state %08X' % (s.equal, s.equal / 30, s.crc), s.equal, steps)
        print('          the player at %d mph, %.0f steps per second' % (own.u16(car + 0xCC), s.equal / (time.time() - t)))
    finally:
        both(lambda m: m.close(), ref, own)


def case_race(o, r, work): lap_race(o, r, work, 0, o.steps)
def case_timetrial(o, r, work): lap_race(o, r, work, 2, o.steps // 2)
def case_split(o, r, work): lap_race(o, r, work, 0, o.steps // 2, True)


def case_tracks(o, r, work):
    for k in range(21):
        if not o.track or '%d.%d' % (k // 3, k % 3) in o.track:
            os.makedirs(os.path.join(work, str(k)))
            lap_race(o, r, os.path.join(work, str(k)), 0, min(o.steps, 300), False, k // 3, k % 3)


def case_dualshock(o, r, work):
    """the controller with sticks and motors: how the game finds it, stick and D-pad steer, what the motors get"""
    ref, own, _ = machines(o, work, shock=True)
    try:
        def find(m):
            m.stick = (128, 128)
            m.stop_at(STICK_READ)
            m.wait(100)
            # what it answers (73h: with its sticks on; no button), what its motors are, at which byte of a poll each is
            return m.raw[:4] + m.read(0x800B04D8, 8) + m.read(0x800B04D8 + 0x16, 2)
        a, b = both(find, ref, own)
        r.same('the controller the game finds: %s' % b.hex(' '), a, b)
        r.same('which is a DualShock with its sticks on', b[:2], b'\x00\x73')
        both(lambda m: menu(m, 0), ref, own)
        s, shaken, turned, way = Lockstep(ref, own, r), 0, [0, 0], None
        n = o.steps // 2
        for k in range(n):
            a, b = both(lambda m: m.read(0x800B04DA, 2), ref, own)
            shaken += b != b'\0\0'
            if not s.check() or not r.same('step %d: what the motors get' % k, a, b, False):
                break
            pad = k // 100 % 2                                      # by turns with the stick, in steps from side to side, and the D-pad
            x = 128 if pad else 128 + int(110 * ((k // 10) % 9 - 4) / 4)
            for m in s.pair:
                m.stick = (x, 128)
            s.next(buttons=[BUTTON['cross'] | (BUTTON['left' if k // 25 % 2 else 'right'] if pad else 0), 0])
            rot = struct.unpack('<9i', own.read(own.u32(0x800B6188) + 0x34, 36))
            last, way = way, math.atan2(rot[6], rot[8])
            if last is not None:
                turned[pad] += abs(math.degrees(math.remainder(way - last, math.tau)))
        print('          the car turned %d degrees with the stick, %d with the D-pad' % tuple(turned))
        r.same('both steer', min(turned) > 30, True)
        r.same('%d steps (%.0f s) steered with them, and the motors (on in %d of them); state %08X' % (s.equal, s.equal / 30, shaken, s.crc), s.equal, n)
    finally:
        both(lambda m: m.close(), ref, own)


def case_cup(o, r, work):
    """three races, each brought to its end like in tests/play.c: the racers on the last metres, one after the other"""
    ref, own, _ = machines(o, work)
    try:
        both(lambda m: menu(m, 1), ref, own)
        for race in range(3):
            s = Lockstep(ref, own, r)
            for _ in range(100):
                s.next()
            points = own.u32(own.u32(own.u32(0x800AF8D8) + 0x14) + 4)
            laps = own.u32(own.u32(0x800AF744) + 0x14)
            racers = list(struct.unpack('<6I', own.read(0x800B12C0, 24)))
            me = next(a for a in racers if own.u32(a) == own.u32(0x800B6188))
            racers.remove(me)
            for a in [me] + racers:
                for _ in range(200):
                    if own.u32(a + 0x330):
                        break
                    for m in (ref, own):
                        if m.u32(a + 0x328) < laps:
                            m.w32(a + 0x328, laps - 1)
                            m.w32(a + 0x324, points - 1)
                    s.next()
            s.check()
            r.same('race %d: %d steps to the end, state %08X' % (race + 1, s.step, s.crc), *[m.read(0x800B12C0, 24) for m in (ref, own)])

            def leave(m):
                m.stop_at(STEP, False)
                m.buttons = [0, 0]
                m.run(250)
                for b in ('up', 'cross', 'right', 'cross'):      # the last line of the list, YES
                    m.press(b, hold=3)
                m.wait(1400)
            both(leave, ref, own)
            r.same('race %d: places, times and best laps' % (race + 1), *both(lambda m: m.read(0x800B7068, 0x90), ref, own))

            def table(m):
                m.wait(1400)
                m.press('cross')
                m.wait(1500)
                return m.read(0x800B7068, 0x90)
            a, b = both(table, ref, own)
            r.same('race %d: the table, points %s' % (race + 1, [struct.unpack_from('<I', b, 24 * k + 16)[0] for k in range(6)]), a, b)
            if race < 2:
                both(lambda m: m.press('cross'), ref, own)

        def home(m):
            path = []
            for _ in range(20000):
                x = m.screen()
                if x and (not path or path[-1] != x):
                    path.append(x)
                if x == 100:
                    break
                if x:
                    m.press('cross')
                else:
                    m.run(1)
            return path
        a, b = both(home, ref, own)
        r.same('the screens after it: %s' % b, a, b)
        a, b = both(lambda m: m.read(0x800B7135, 36), ref, own)
        r.same('progress, 800B7135 to 800B7158: %s' % b.hex(), a, b)
        r.same('the records of the tracks', *both(lambda m: m.read(0x800B7198, 2016), ref, own))
        r.same('the records of the cups, one racer and teams', *both(lambda m: m.read(0x800B7998, 2688 + 2304), ref, own))
    finally:
        both(lambda m: m.close(), ref, own)


def case_audio(o, r, work):
    try:
        import numpy as np
        import wave
    except ImportError:
        print('  skipped: numpy is not installed')
        return
    if o.reference or os.name != 'nt':
        print('  skipped: recordings only from DuckStation on Windows')
        return
    wav = os.path.join(work, 'own.wav')
    ref, own, duck = machines(o, work, wav=wav)
    try:
        both(lambda m: m.wait(100), ref, own)
        both(lambda m: m.run(60), ref, own)
        duck.record()
        both(lambda m: m.run(900), ref, own)
        duck.record()
        both(lambda m: m.run(120), ref, own)
        time.sleep(1)
    finally:
        both(lambda m: m.close(), ref, own)

    def load(p):
        with wave.open(p) as w:
            return np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float).reshape(-1, 2), w.getframerate()
    name = [f for f in os.listdir(duck.videos) if f.endswith('.wav')]
    if not name:
        r.same('a recording of the reference', 1, 0)
        return
    (a, fa), (b, fb) = load(os.path.join(duck.videos, name[0])), load(wav)
    n = min(len(a) - fa, 8 * fa)
    a = a[fa // 2:fa // 2 + n]
    b = b[-min(len(b), 40 * fb):]
    low = 1.0
    for ch in (0, 1):
        x, y = a[:, ch] - a[:, ch].mean(), b[:, ch] - b[:, ch].mean()
        size = 1 << int(np.ceil(np.log2(len(x) + len(y))))
        c = np.fft.irfft(np.fft.rfft(y, size) * np.conj(np.fft.rfft(x, size)), size)[:len(y) - len(x)]
        e = np.concatenate(([0.0], np.cumsum(y * y)))
        e = np.sqrt((e[len(x):] - e[:-len(x)])[:len(c)] * (x * x).sum())
        q = c / np.maximum(e, 1e-9)
        k = int(q.argmax())
        gain = float((y[k:k + len(x)] * x).sum() / (x * x).sum())
        print('          %s: %.1f s, correlation %.4f, loudness x%.3f, here %.2f s before the end' % (('left', 'right')[ch], len(x) / fa, q[k], gain, (len(y) - k) / fb))
        low = min(low, float(q[k]))
    r.same('the music of the menu is the same wave (correlation above 0.99)', low > 0.99, True)


def main():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--disc', default=os.environ.get('NR_DISC'))
    p.add_argument('--emulator', help='the program of DuckStation')
    p.add_argument('--bios', help='folder with the BIOS of your console')
    p.add_argument('--reference', help='HOST:PORT of an emulator that runs already (one case at a time)')
    p.add_argument('--nr-gdb', default=os.path.join(here, 'build', 'nr_gdb' + ('.exe' if os.name == 'nt' else '')))
    p.add_argument('--port', type=int, default=2345)
    p.add_argument('--steps', type=int, default=1400, help='steps of the race (1/30 s each; default 1400)')
    p.add_argument('--track', action='append', help='for the case tracks: LOCALE.TRACK')
    p.add_argument('--trials', action='store_true', help='this engine with the native routines (engine.native_trials)')
    p.add_argument('case', nargs='*')
    o = p.parse_args()
    cases = dict(code=case_code, race=case_race, timetrial=case_timetrial, split=case_split, dualshock=case_dualshock, tracks=case_tracks, cup=case_cup, audio=case_audio)
    if not o.disc or not (o.reference or (o.emulator and o.bios)):
        p.error('--disc and (--emulator with --bios, or --reference) are needed')
    for c in o.case:
        if c not in cases:
            p.error('no case named ' + c)
    r = Report()
    for name in o.case or [c for c in cases if c != 'tracks']:
        print(name + (' (native routines)' if o.trials else ''), flush=True)
        work, t = tempfile.mkdtemp(prefix='nr_ref_'), time.time()
        try:
            cases[name](o, r, work)
        finally:
            shutil.rmtree(work, ignore_errors=True)
        print('  %.0f s' % (time.time() - t), flush=True)
    print('reference comparison: %s' % ('%d difference(s)' % r.bad if r.bad else 'the same'))
    return 1 if r.bad else 0


if __name__ == '__main__':
    sys.exit(main())
