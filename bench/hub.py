#!/usr/bin/env python3
"""Benchmark `automod hub` on generated projects.

For each project size and mode, runs the generator --repeat times and reports
wall time, peak memory of the automod process, and the header it wrote. One
warm-up run comes first and is not counted. Also times `automod help` to show
the cost of starting the binary.

  python3 bench/hub.py
  python3 bench/hub.py --sizes 25,100,400 --decls 40 --repeat 10 --json hub.json
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402
import synth  # noqa: E402

MODES = {
    'expand': [],
    'c11': ['--typedefs=c11'],
    'cpp=cc': ['--cpp=cc'],
}


def verify(root, names):
    """Compile every file as strict C99 against the generated header."""
    cc = os.environ.get('CC', 'cc')
    for f in names:
        r = subprocess.run([cc, '-std=c99', '-Wpedantic', '-Werror', '-I', root,
                            '-c', f, '-o', os.devnull], cwd=root, stderr=subprocess.PIPE)
        if r.returncode != 0:
            sys.exit(f'{f} does not compile:\n{r.stderr.decode(errors="replace")}')


def main():
    ap = argparse.ArgumentParser(description='Benchmark automod hub.')
    ap.add_argument('--exe', default=common.default_exe(), help='automod binary (default: ../automod)')
    ap.add_argument('--sizes', default='10,50,200', help='comma-separated module counts')
    ap.add_argument('--decls', type=int, default=20, help='functions per module')
    ap.add_argument('--repeat', type=int, default=5, help='timed runs per size and mode')
    ap.add_argument('--modes', default=','.join(MODES), help='comma-separated: ' + ','.join(MODES))
    ap.add_argument('--workdir', help='where to write projects (default: a temp dir, removed afterwards)')
    ap.add_argument('--verify', action='store_true', help='compile every generated file as strict C99')
    ap.add_argument('--json', help='also write the raw results to this file')
    args = ap.parse_args()

    exe = os.path.abspath(args.exe)
    if not os.path.exists(exe):
        sys.exit(f'no automod binary at {exe}; run `make` first')
    modes = args.modes.split(',')
    for m in modes:
        if m not in MODES:
            sys.exit(f'unknown mode {m!r}')
    sizes = [int(s) for s in args.sizes.split(',')]

    base = args.workdir or tempfile.mkdtemp(prefix='automod-bench-')
    os.makedirs(base, exist_ok=True)
    try:
        startup = [common.timed([exe, 'help'])[0] for _ in range(20)]
        result = {
            'machine': common.machine(),
            'binary_bytes': os.path.getsize(exe),
            'startup_seconds': common.stats(startup),
            'runs': [],
        }
        print(f"machine: {result['machine']}")
        print(f"binary: {common.kib(result['binary_bytes'])}   "
              f"startup (automod help): {common.stats(startup)['median'] * 1000:.1f} ms median")
        print()
        print(f"{'modules':>7} {'lines':>7} {'mode':<8} {'median ms':>10} {'min ms':>8} "
              f"{'peak mem':>10} {'header lines':>13} {'header size':>12}")

        for n in sizes:
            root = os.path.join(base, f'n{n}')
            names, lines = synth.write_project(root, n, args.decls)
            paths = [os.path.join(root, f) for f in names]
            out = os.path.join(root, 'mod.h')
            for mode in modes:
                argv = [exe, 'hub', *MODES[mode], '-o', out, *paths]
                common.timed(argv)
                if args.verify and mode == 'expand':
                    verify(root, names)
                samples, peaks = [], []
                for _ in range(args.repeat):
                    secs, peak, rc, err = common.timed(argv)
                    if rc != 0:
                        sys.exit(f'automod failed ({mode}, {n} modules):\n{err.strip()}')
                    samples.append(secs)
                    peaks.append(peak)
                hdr = out
                row = {
                    'modules': n,
                    'source_lines': lines,
                    'mode': mode,
                    'seconds': common.stats(samples),
                    'peak_bytes': max(peaks) if peaks[0] is not None else None,
                    'header_lines': common.count_lines(hdr),
                    'header_bytes': os.path.getsize(hdr),
                }
                result['runs'].append(row)
                st = row['seconds']
                peak = common.mib(row['peak_bytes']) if row['peak_bytes'] is not None else 'n/a'
                print(f"{n:>7} {lines:>7} {mode:<8} {st['median'] * 1000:>10.1f} {st['min'] * 1000:>8.1f} "
                      f"{peak:>10} {row['header_lines']:>13} {common.kib(row['header_bytes']):>12}")
    finally:
        if not args.workdir:
            shutil.rmtree(base, ignore_errors=True)

    if args.json:
        with open(args.json, 'w') as f:
            json.dump(result, f, indent=2)
        print(f'\nwrote {args.json}')


if __name__ == '__main__':
    main()
