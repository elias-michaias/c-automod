#!/usr/bin/env python3
"""Measure what `#define unprefixed` costs, against the same project with prefixed names.

Two groups are built from the same design: N plain modules, each importing the one before it, each with functions and a
struct. The control group writes every name with its module's prefix (m3_f0, m3_t). The unprefixed group writes the
module's own names bare (f0, t) and marks each file #define unprefixed. The importers call m3_f0 in both groups, so the
two programs and their symbols must match, and the script checks that before it reports the costs:

  cold     wall time of `automod hub` with no .automod folder (median and min over --repeat runs)
  edit     wall time of `automod hub` after one body changes. The run cache can't skip it, and the unprefixed group
           still reads every file, since each one is renamed on the way in
  compile  `cc -O0 -c` of what the build compiles, summed: the module's unit copy for the unprefixed group, the source
           for the control
  files    the files the hub writes under .automod, and their bytes
  header   the size of mod.h

  python3 bench/unprefixed.py
  python3 bench/unprefixed.py --sizes 10,50,200 --decls 10 --repeat 5 --json unprefixed.json

--exe picks the automod binary; the default is the one at the repo root.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

import common

BENCH = os.path.dirname(os.path.abspath(__file__))


def write_group(root, n, decls, prefixed):
    """Writes the modules of one group into root. Returns the file names, the program last."""
    os.makedirs(root, exist_ok=True)
    names = []
    for i in range(n):
        m = f'm{i}'

        def own(base, m=m):
            return f'{m}_{base}' if prefixed else base

        t = f'{m}_t' if prefixed else 't'
        out = [f'#define module {m}']
        if not prefixed:
            out.append('#define unprefixed')
        if i > 0:
            out.append(f'#define import (m{i - 1})')
        out += ['#include "mod.h"', '', f'struct {t} {{ int x; int y; }};', '']
        for k in range(decls):
            if i > 0:
                # the module before's function, through the name every importer sees
                out.append(f'int {own(f"f{k}")}(int x) {{ return m{i - 1}_f{(k + 1) % decls}(x) + {k}; }}')
            else:
                out.append(f'int {own(f"f{k}")}(int x) {{ return x + {k}; }}')
            out.append(f'int {own(f"s{k}")}(int v) {{ return {own(f"f{k}")}(v) + {k}; }}')
            out.append(f'struct {t} {own(f"p{k}")}(int x) {{ struct {t} p = {{ x, {k} }}; return p; }}')
        name = f'{m}.c'
        with open(os.path.join(root, name), 'w') as f:
            f.write('\n'.join(out) + '\n')
        names.append(name)
    last = n - 1
    app = ['#define module app', f'#define import (m{last})', '#include "mod.h"', '#include <stdio.h>',
           'int main(void) {', '  int total = 0;']
    for k in range(decls):
        app.append(f'  total += m{last}_s{k}({k});')
    app += ['  printf("%d\\n", total);', '  return 0;', '}']
    with open(os.path.join(root, 'app.c'), 'w') as f:
        f.write('\n'.join(app) + '\n')
    names.append('app.c')
    return names


def edit_body(root, n, version):
    """Sets the constant in the last module's s0 body to version: one function, one unit. The constant is replaced
    wherever it is, so each edit changes the file, and the run cache can't skip it."""
    path = os.path.join(root, f'm{n - 1}.c')
    with open(path) as f:
        lines = f.read().split('\n')
    for i, line in enumerate(lines):
        if '_s0(' in line or ' s0(' in line:
            lines[i] = re.sub(r'\+ \d+; \}$', f'+ {version}; }}', line)
            break
    with open(path, 'w') as f:
        f.write('\n'.join(lines))


def hub(exe, proj, names, clean):
    """One run of the hub in proj, timed. clean removes the .automod folder and mod.h first."""
    if clean:
        shutil.rmtree(os.path.join(proj, '.automod'), ignore_errors=True)
        if os.path.exists(os.path.join(proj, 'mod.h')):
            os.remove(os.path.join(proj, 'mod.h'))
    cwd = os.getcwd()
    os.chdir(proj)
    try:
        return common.timed([exe, 'hub'] + names)
    finally:
        os.chdir(cwd)


def hub_cold(exe, proj, names, repeat):
    samples = []
    for _ in range(repeat):
        secs, _, rc, err = hub(exe, proj, names, clean=True)
        if rc != 0:
            sys.exit(f'hub failed in {proj}: {err}')
        samples.append(secs)
    return common.stats(samples)


def hub_edit(exe, proj, n, names, repeat):
    hub(exe, proj, names, clean=True)
    samples = []
    for r in range(repeat):
        edit_body(proj, n, 100 + r % 2)
        secs, _, rc, err = hub(exe, proj, names, clean=False)
        if rc != 0:
            sys.exit(f'hub failed after an edit in {proj}: {err}')
        samples.append(secs)
    return common.stats(samples)


def compile_group(proj, names):
    """cc -O0 -c of each file the build compiles: the unit where the hub made one, else the source."""
    objs = []
    total = 0.0
    for name in names:
        unit = os.path.join(proj, '.automod', 'units', name)
        src = unit if os.path.exists(unit) else os.path.join(proj, name)
        obj = os.path.join(proj, os.path.splitext(name)[0] + '.o')
        secs, _, rc, err = common.timed(['cc', '-std=gnu11', '-O0', '-I', proj, '-c', src, '-o', obj])
        if rc != 0:
            sys.exit(f'compile failed for {src}: {err}')
        total += secs
        objs.append(obj)
    return total, objs


def files_written(proj):
    count = size = 0
    for dirpath, _, files in os.walk(os.path.join(proj, '.automod')):
        for f in files:
            count += 1
            size += os.path.getsize(os.path.join(dirpath, f))
    return {'count': count, 'bytes': size}


def symbols(objs):
    """The global functions the objects define, sorted."""
    out = []
    for obj in objs:
        r = subprocess.run(['nm', '--defined-only', obj], capture_output=True, text=True)
        for line in r.stdout.splitlines():
            parts = line.split()
            if len(parts) == 3 and parts[1] == 'T':
                out.append(parts[2])
    return sorted(out)


def run_program(objs, out):
    subprocess.run(['cc', '-std=gnu11', '-o', out] + objs, check=True, capture_output=True)
    return subprocess.run([out], capture_output=True, text=True).stdout


def measure(exe, n, decls, repeat, work):
    proj = {'ctl': os.path.join(work, f'ctl{n}'), 'unp': os.path.join(work, f'unp{n}')}
    names = {'ctl': write_group(proj['ctl'], n, decls, prefixed=True),
             'unp': write_group(proj['unp'], n, decls, prefixed=False)}
    row = {'modules': n, 'decls': decls, 'cold': {}, 'edit': {}, 'compile': {}, 'files': {}, 'header': {}}
    for key in ('ctl', 'unp'):
        row['cold'][key] = hub_cold(exe, proj[key], names[key], repeat)
    for key in ('ctl', 'unp'):
        row['edit'][key] = hub_edit(exe, proj[key], n, names[key], repeat)
        row['files'][key] = files_written(proj[key])
        row['header'][key] = os.path.getsize(os.path.join(proj[key], 'mod.h'))
    objs = {}
    for key in ('ctl', 'unp'):
        row['compile'][key], objs[key] = compile_group(proj[key], names[key])
    row['symbols_equal'] = symbols(objs['ctl']) == symbols(objs['unp'])
    row['symbol_count'] = len(symbols(objs['ctl']))
    out = {key: run_program(objs[key], os.path.join(proj[key], 'demo')) for key in ('ctl', 'unp')}
    row['output_equal'] = out['ctl'] == out['unp']
    row['output'] = out['ctl'].strip()
    return row


def ms(x):
    return f'{x * 1000:.1f}'


def report(rows, repeat):
    print(f'machine: {common.machine()}, repeat {repeat}')
    print(f'{"N":>5} {"cold ctl":>9} {"cold unp":>9} {"edit ctl":>9} {"edit unp":>9} {"cc ctl":>7} {"cc unp":>7} '
          f'{"files ctl/unp":>14} {"header ctl/unp":>16} {"symbols":>8} {"output":>7}')
    print(f'{"":>5} {"ms":>9} {"ms":>9} {"ms":>9} {"ms":>9} {"s":>7} {"s":>7} {"count":>14} {"bytes":>16}')
    for r in rows:
        print(f'{r["modules"]:>5} {ms(r["cold"]["ctl"]["median"]):>9} {ms(r["cold"]["unp"]["median"]):>9} '
              f'{ms(r["edit"]["ctl"]["median"]):>9} {ms(r["edit"]["unp"]["median"]):>9} '
              f'{r["compile"]["ctl"]:>7.2f} {r["compile"]["unp"]:>7.2f} '
              f'{r["files"]["ctl"]["count"]:>6}/{r["files"]["unp"]["count"]:<7} '
              f'{r["header"]["ctl"]:>7}/{r["header"]["unp"]:<8} '
              f'{"same" if r["symbols_equal"] else "DIFF":>8} {"same" if r["output_equal"] else "DIFF":>7}')


def main():
    ap = argparse.ArgumentParser(description='Measure the cost of #define unprefixed against prefixed names.')
    ap.add_argument('--exe', default=common.default_exe())
    ap.add_argument('--sizes', default='10,50,200', help='comma-separated module counts')
    ap.add_argument('--decls', type=int, default=10, help='functions per module')
    ap.add_argument('--repeat', type=int, default=5)
    ap.add_argument('--workdir', default=None, help='where the projects go (default: a temp dir, removed at the end)')
    ap.add_argument('--json', default=None)
    args = ap.parse_args()
    exe = os.path.abspath(args.exe)
    work = os.path.abspath(args.workdir or tempfile.mkdtemp(prefix='automod-bench-unprefixed-'))
    os.makedirs(work, exist_ok=True)
    rows = [measure(exe, n, args.decls, args.repeat, work) for n in [int(s) for s in args.sizes.split(',')]]
    report(rows, args.repeat)
    if args.json:
        with open(args.json, 'w') as f:
            json.dump({'machine': common.machine(), 'binary': exe, 'rows': rows}, f, indent=2)
        print(f'wrote {args.json}')
    if not args.workdir:
        shutil.rmtree(work, ignore_errors=True)
    bad = [r['modules'] for r in rows if not (r['symbols_equal'] and r['output_equal'])]
    if bad:
        sys.exit(f'the groups differ at {bad}')


if __name__ == '__main__':
    main()
