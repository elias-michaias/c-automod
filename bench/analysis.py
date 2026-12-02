#!/usr/bin/env python3
"""Benchmark the type analysis: the types pass of a dispatch project, built four ways.

The features benchmark measures warm rebuilds, so the analysis is cached there. This one measures what a
developer waits for:

  cold        the cache is empty: every unit is analyzed (the first build of a project)
  warm        nothing changed: every unit is read from the cache
  body edit   one function's body changes: the units that read its body are analyzed again
  decl edit   one function's declaration changes: the units that read it are analyzed again

Each figure is the median of --repeat runs, in milliseconds. The project is a template with
--sizes instances (dispatch=builtin), used from about N/10 files, as bench/features.py writes it.

  python3 bench/analysis.py                                 # the current build, at 50 and 200
  python3 bench/analysis.py --exe old/automod --json old.json --label before
  python3 bench/analysis.py --exe automod --json new.json --label after
  python3 bench/analysis.py --compare old.json new.json    # the table of two runs, with the change
"""
import argparse
import json
import os
import pathlib
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import features  # noqa: E402

REPO = HERE.parent
DEFAULT_EXE = REPO / ('automod.exe' if os.name == 'nt' else 'automod')


def write_project(root, n):
    p = features.Project(root)
    features.gen_dispatch(p, n)
    (root / 'automod.conf').write_text('out=mod.h\ndispatch=builtin\n')
    return sorted(f.name for f in root.glob('*.c'))


def hub(exe, root, files):
    t = time.perf_counter()
    r = subprocess.run([str(exe), 'hub'] + files, cwd=root, capture_output=True, text=True)
    ms = (time.perf_counter() - t) * 1000
    if r.returncode != 0:
        raise SystemExit(f'automod hub failed in {root}:\n{r.stdout}{r.stderr}')
    return ms


def median_of(fn, repeat):
    return statistics.median(fn() for _ in range(repeat))


def edit_body(root):
    # a body-only change to one instance's function: the header and the declarations don't change
    f = root / 'vec.c'
    text = f.read_text()
    old = 'return (int)x + 1 + v->len;'
    new = 'return (int)x + 1 + v->len + 0;'
    if old in text:
        f.write_text(text.replace(old, new, 1))
        return
    f.write_text(text.replace(new, old, 1))


def edit_decl(root):
    # a declaration change: the return type of one operation changes, which every unit that calls it reads
    f = root / 'vec.c'
    text = f.read_text()
    if 'int vec_op0(t)(struct vec(t) *v, t x)' in text:
        f.write_text(text.replace('int vec_op0(t)(struct vec(t) *v, t x)', 'long vec_op0(t)(struct vec(t) *v, t x)', 1))
    else:
        f.write_text(text.replace('long vec_op0(t)(struct vec(t) *v, t x)', 'int vec_op0(t)(struct vec(t) *v, t x)', 1))


def measure(exe, n, repeat):
    tmp = pathlib.Path(tempfile.mkdtemp(prefix='automod-types-bench-'))
    try:
        root = tmp / 'p'
        root.mkdir()
        files = write_project(root, n)
        result = {}

        def cold():
            shutil.rmtree(root / '.automod', ignore_errors=True)
            return hub(exe, root, files)

        result['cold'] = median_of(cold, repeat)
        result['warm'] = median_of(lambda: hub(exe, root, files), repeat)

        def body():
            edit_body(root)
            ms = hub(exe, root, files)
            return ms

        result['body edit'] = median_of(body, repeat)
        # the edit is undone outside the timing, so every run is a change to the same files
        edit_body(root)
        hub(exe, root, files)

        def decl():
            edit_decl(root)
            return hub(exe, root, files)

        result['decl edit'] = median_of(decl, repeat)
        return result
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def run(args):
    exe = pathlib.Path(args.exe).resolve()
    data = {'label': args.label, 'exe': str(exe), 'machine': os.uname().machine + ' ' + os.uname().sysname,
            'sizes': {}}
    for n in args.sizes:
        data['sizes'][str(n)] = measure(exe, n, args.repeat)
        print(f'N={n}: ' + '  '.join(f'{k} {v:.1f} ms' for k, v in data['sizes'][str(n)].items()), flush=True)
    if args.json:
        pathlib.Path(args.json).write_text(json.dumps(data, indent=2))
    return data


def compare(paths):
    runs = [json.loads(pathlib.Path(p).read_text()) for p in paths]
    base = runs[0]
    sizes = sorted(base['sizes'], key=int)
    phases = ['cold', 'warm', 'body edit', 'decl edit']
    print('| N | phase | ' + ' | '.join(f"{r['label']} (ms)" for r in runs) + ' |')
    print('|---|---|' + '---|' * len(runs))
    for n in sizes:
        for ph in phases:
            cells = []
            for i, r in enumerate(runs):
                v = r['sizes'].get(n, {}).get(ph)
                if v is None:
                    cells.append('-')
                    continue
                b = base['sizes'][n][ph]
                cells.append(f'{v:.1f}' if i == 0 else f'{v:.1f} ({(v - b) / b * 100:+.0f}%)')
            print(f'| {n} | {ph} | ' + ' | '.join(cells) + ' |')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--sizes', type=lambda s: [int(x) for x in s.split(',')], default=[50, 200])
    ap.add_argument('--repeat', type=int, default=5)
    ap.add_argument('--exe', default=str(DEFAULT_EXE))
    ap.add_argument('--label', default='current')
    ap.add_argument('--json')
    ap.add_argument('--compare', nargs='+')
    args = ap.parse_args()
    if args.compare:
        compare(args.compare)
        return
    run(args)


if __name__ == '__main__':
    main()
