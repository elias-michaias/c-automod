"""Shared helpers for the bench scripts."""
import os
import platform
import statistics
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))


def default_exe():
    name = 'automod.exe' if os.name == 'nt' else 'automod'
    return os.path.abspath(os.path.join(HERE, '..', name))


def _proc_peak(pid, cmdline):
    """VmHWM of pid in bytes, or 0 if it isn't running `cmdline` yet.

    Before exec, the child shares this process's memory, so its numbers are ours."""
    try:
        with open(f'/proc/{pid}/cmdline', 'rb') as f:
            if f.read() != cmdline:
                return 0
        with open(f'/proc/{pid}/status') as f:
            for line in f:
                if line.startswith('VmHWM:'):
                    return int(line.split()[1]) * 1024
    except OSError:
        pass
    return 0


def timed(argv):
    """Run argv to completion. Returns (seconds, peak_bytes, returncode, stderr).

    Peak memory comes from the child's own VmHWM in /proc, sampled about every
    0.5 ms. On Linux, wait4's ru_maxrss reports the spawning process's peak
    instead, so it can't be used. peak_bytes is None where /proc is missing
    (macOS, Windows). Paths in argv must be absolute."""
    if not hasattr(os, 'posix_spawnp'):
        start = time.perf_counter()
        p = subprocess.run(argv, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        return (time.perf_counter() - start, None, p.returncode,
                p.stderr.decode(errors='replace'))
    devnull = os.open(os.devnull, os.O_WRONLY)
    r, w = os.pipe()
    start = time.perf_counter()
    pid = os.posix_spawnp(argv[0], argv, os.environ,
                          file_actions=[(os.POSIX_SPAWN_DUP2, devnull, 1),
                                        (os.POSIX_SPAWN_DUP2, w, 2)])
    os.close(devnull)
    os.close(w)
    peak = [0]
    stop = threading.Event()
    sampled = os.path.exists('/proc/self/status')
    if sampled:
        cmdline = b''.join(os.fsencode(a) + b'\0' for a in argv)

        def sample():
            while not stop.is_set():
                peak[0] = max(peak[0], _proc_peak(pid, cmdline))
                stop.wait(0.0005)

        threading.Thread(target=sample, daemon=True).start()
    err = []
    while True:
        chunk = os.read(r, 65536)
        if not chunk:
            break
        err.append(chunk)
    os.close(r)
    _, status, _ = os.wait4(pid, 0)
    elapsed = time.perf_counter() - start
    stop.set()
    return (elapsed, peak[0] if sampled else None, os.waitstatus_to_exitcode(status),
            b''.join(err).decode(errors='replace'))


def stats(samples):
    """median, p95, min, max of a list of numbers."""
    s = sorted(samples)
    return {
        'median': statistics.median(s),
        'p95': s[min(len(s) - 1, round(0.95 * (len(s) - 1)))],
        'min': s[0],
        'max': s[-1],
    }


def machine():
    """CPU model and OS, so numbers can be compared with their hardware."""
    cpu = platform.processor()
    try:
        with open('/proc/cpuinfo') as f:
            for line in f:
                if line.startswith('model name'):
                    cpu = line.split(':', 1)[1].strip()
                    break
    except OSError:
        pass
    return f'{cpu or "unknown CPU"}, {platform.system()} {platform.release()}'


def kib(n):
    return f'{n / 1024:.1f} KiB'


def mib(n):
    return f'{n / (1024 * 1024):.1f} MiB'


def read_text(path):
    with open(path) as f:
        return f.read()


def count_lines(path):
    with open(path, 'rb') as f:
        return sum(1 for _ in f)
