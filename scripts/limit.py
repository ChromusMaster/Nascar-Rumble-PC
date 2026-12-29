"""Runs a build or a test, and everything it starts, within a share of the computer.

    python scripts/limit.py [--cpu 25] [--gpu 25] command...

--cpu N   share of the processors, in percent (default 25): Windows uses a job
          object (some processors only, and a hard limit of their time), other
          systems the processors only
--gpu N   Windows: share of the graphics card. The programs are paused as long
          as it takes; for programs that do not limit themselves
          (nr_render_check does)

Only one runs at a time on the computer; a second one waits. It prints the
peaks of one second at the end. See "Load limit" in memory.md."""
import ctypes as C
import os
import shutil
import subprocess
import sys
import time


def options(a):
    v = {'--cpu': 25.0, '--gpu': 0.0}
    while len(a) > 2 and a[0] in v:
        v[a[0]] = float(a[1])
        a = a[2:]
    if not a or a[0] in v or v['--cpu'] <= 0:
        sys.exit(__doc__)
    if os.path.isfile(a[0]):    # not a folder of that name, such as cmake/
        a[0] = os.path.abspath(a[0])
    else:                       # the one of PATH: Windows itself would find WSL's bash first
        a[0] = shutil.which(a[0]) or a[0]
    return v['--cpu'], v['--gpu'], a


def processors(share):
    return max(1, int((os.cpu_count() or 1) * share / 100))


def elsewhere(share, a):
    if hasattr(os, 'sched_setaffinity'):
        os.sched_setaffinity(0, sorted(os.sched_getaffinity(0))[-processors(share):])
    os.nice(5)
    return subprocess.call(a)


def windows(share, card, a):
    import ctypes.wintypes as W
    k, nt = C.WinDLL('kernel32', use_last_error=True), C.WinDLL('ntdll')
    for fn in (k.CreateMutexW, k.CreateJobObjectW, k.OpenProcess):
        fn.restype = W.HANDLE
    k.CreateMutexW.argtypes = [W.LPVOID, W.BOOL, W.LPCWSTR]
    k.CreateJobObjectW.argtypes = [W.LPVOID, W.LPCWSTR]
    k.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
    k.CloseHandle.argtypes = nt.NtSuspendProcess.argtypes = nt.NtResumeProcess.argtypes = [W.HANDLE]
    k.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
    k.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
    k.SetInformationJobObject.argtypes = [W.HANDLE, C.c_int, W.LPVOID, W.DWORD]
    k.QueryInformationJobObject.argtypes = [W.HANDLE, C.c_int, W.LPVOID, W.DWORD, W.LPVOID]

    class Basic(C.Structure):
        _fields_ = [('a', C.c_int64), ('b', C.c_int64), ('flags', W.DWORD), ('mn', C.c_size_t), ('mx', C.c_size_t),
                    ('n', W.DWORD), ('affinity', C.c_size_t), ('priority', W.DWORD), ('sched', W.DWORD)]

    class Extended(C.Structure):
        _fields_ = [('b', Basic), ('io', C.c_uint64 * 6), ('m', C.c_size_t * 4)]

    class Rate(C.Structure):
        _fields_ = [('flags', W.DWORD), ('rate', W.DWORD)]

    class Account(C.Structure):
        _fields_ = [('user', C.c_int64), ('kernel', C.c_int64), ('pu', C.c_int64), ('pk', C.c_int64), ('f', W.DWORD * 4)]

    class Pids(C.Structure):
        _fields_ = [('n', W.DWORD), ('m', W.DWORD), ('id', C.c_size_t * 1024)]

    class Raw(C.Structure):
        _fields_ = [('name', C.c_wchar_p), ('st', W.DWORD), ('ft', W.DWORD * 2), ('a', C.c_int64), ('b', C.c_int64), ('m', W.DWORD)]

    k.WaitForSingleObject(k.CreateMutexW(None, False, 'nr_cap_one_at_a_time'), 0xFFFFFFFF)
    job, e, n = k.CreateJobObjectW(None, None), Extended(), processors(share)
    # ends with this script; the last processors; below normal priority
    e.b.flags, e.b.affinity, e.b.priority = 0x2000 | 0x10 | 0x20, ((1 << n) - 1) << ((os.cpu_count() or 1) - n), 0x4000
    if not k.SetInformationJobObject(job, 9, C.byref(e), C.sizeof(e)):
        raise C.WinError(C.get_last_error())
    r = Rate(0x1 | 0x4, int((share - 1 if share > 5 else share) * 100))
    if not k.SetInformationJobObject(job, 15, C.byref(r), C.sizeof(r)):
        raise C.WinError(C.get_last_error())
    p = subprocess.Popen(a, creationflags=0x4)      # suspended until it is in the job
    h = W.HANDLE(int(p._handle))
    if not k.AssignProcessToJobObject(job, h):
        p.kill()
        raise C.WinError(C.get_last_error())
    nt.NtResumeProcess(h)

    def cpu_time():
        x = Account()
        k.QueryInformationJobObject(job, 1, C.byref(x), C.sizeof(x), None)
        return (x.user + x.kernel) / 1e7

    def pids():
        x = Pids()
        k.QueryInformationJobObject(job, 3, C.byref(x), C.sizeof(x), None)
        return [int(x.id[i]) for i in range(min(x.m, 1024))]

    def each(fn):
        for i in pids():
            q = k.OpenProcess(0x800, False, i)
            if q:
                fn(W.HANDLE(q))
                k.CloseHandle(q)

    pdh, query, counter, seen, state = C.WinDLL('pdh.dll'), W.HANDLE(), W.HANDLE(), {}, {'ok': True}
    if card:
        pdh.PdhOpenQueryW(None, 0, C.byref(query))
        pdh.PdhAddEnglishCounterW(query, '\\GPU Engine(*)\\Running Time', 0, C.byref(counter))

    def card_time():
        """seconds the engines of the card worked for these programs, as the Task Manager counts them"""
        size, m, mine = W.DWORD(0), W.DWORD(0), set(pids())
        state['ok'] = False
        pdh.PdhCollectQueryData(query)
        pdh.PdhGetRawCounterArrayW(counter, C.byref(size), C.byref(m), None)
        size.value += 8192
        b = C.create_string_buffer(size.value)
        if not pdh.PdhGetRawCounterArrayW(counter, C.byref(size), C.byref(m), b):
            it, state['ok'] = C.cast(b, C.POINTER(Raw)), True
            for i in range(m.value):
                if int(it[i].name.split('_')[1]) in mine:
                    seen[it[i].name] = max(seen.get(it[i].name, 0), it[i].a)
        return sum(seen.values()) / 1e7

    t0 = time.time()
    hist, peak = [(t0, 0.0, 0.0)], [0.0, 0.0]

    def look():
        """share of the card over the last second"""
        now = time.time()
        hist.append((now, cpu_time(), card_time() if card else 0.0))
        while len(hist) > 2 and now - hist[1][0] >= 1.0:
            hist.pop(0)
        w = max(now - hist[0][0], 1.0)
        g = (hist[-1][2] - hist[0][2]) / w * 100
        peak[0] = max(peak[0], (hist[-1][1] - hist[0][1]) / w / (os.cpu_count() or 1) * 100)
        peak[1] = max(peak[1], g)
        return g

    while p.poll() is None:
        time.sleep(0.015 if card else 0.2)
        if not card:
            look()
            continue
        # Paused while the last second is above two fifths of the share (what
        # was already sent still comes on top), until what was sent is done,
        # and while the figure cannot be read.
        each(nt.NtSuspendProcess)
        t1, g = time.time(), look()
        while p.poll() is None and (g > card * 0.4 or not state['ok'] or
                                    (hist[-1][2] > 0.02 and (time.time() - t1 < 0.05 or hist[-1][2] - hist[-2][2] > 0.0005))):
            time.sleep(0.01)
            g = look()
        each(nt.NtResumeProcess)
    dt = time.time() - t0
    text = 'limit: %.0f s, CPU average %.0f%% peak %.0f%%' % (dt, cpu_time() / dt / (os.cpu_count() or 1) * 100, peak[0])
    print(text + (', graphics card average %.0f%% peak %.0f%%' % (hist[-1][2] / dt * 100, peak[1]) if card else ''), flush=True)
    return p.returncode


if __name__ == '__main__':
    cpu, gpu, command = options(sys.argv[1:])
    sys.exit(windows(cpu, gpu, command) if os.name == 'nt' else elsewhere(cpu, command))
