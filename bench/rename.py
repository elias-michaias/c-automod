#!/usr/bin/env python3
"""Times the vendor path on a synthetic package of N files: `automod rename` (the renamer
alone), and `automod hub` in a project that vendors the package (the renamer plus the hub).

Each file declares a module, a struct, a file-scope macro call, and functions that call the
previous file's. File 0 is a template, and every other file instantiates it with its own
struct, so the package has N-1 instances: the case that grows.

    python3 bench/rename.py                     # 50, 200, 500 files
    python3 bench/rename.py --files 100,1000 --repeat 5 --json run.json
"""
import argparse, json, os, platform, shutil, statistics, subprocess, sys, tempfile, time
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
exe = str(repo / ('automod.exe' if os.name == 'nt' else 'automod'))


def write_package(root, n, funcs):
    pkg = root / 'pkg'
    pkg.mkdir(parents=True)
    names = []
    (pkg / 'box.c').write_text(
        '#define module box\n#include "mod.h"\n#define template box, (T: type)\n'
        '// -- private\n#define T int\n'
        'struct box(T) { T items[4]; int len; };\n'
        'int box_push(T)(struct box(T) *b, T x) { if (b->len == 4) return 0; b->items[b->len++] = x; return 1; }\n'
        'int box_total(T)(const struct box(T) *b) { int t = 0, i; for (i = 0; i < b->len; i++) t += b->items[i]; return t; }\n')
    names.append('box.c')
    for i in range(1, n):
        prev = f'pk{i - 1}' if i > 1 else 'box'
        lines = [
            f'#define module pk{i}',
            f'#define import (box, {prev})' if i > 1 else '#define import (box)',
            '#include "mod.h"',
            f'#define DEFINE_ADD{i}(T) T add{i}_##T(T x, T y) {{ return x + y; }}',
            f'struct P{i} {{ int x, y; }};',
            f'struct S{i} {{ int len; P{i} pts[4]; }};',
            f'DEFINE_ADD{i}(int)',
        ]
        for j in range(funcs):
            call = f'f{i - 1}_{j}(s)' if i > 1 else '0'
            lines.append(f'int f{i}_{j}(const struct S{i} *s) {{ return s->len + {call}; }}')
        lines.append(f'int pk{i}_use(void) {{ box(P{i}) b = {{{{{{0}}}}, 0}}; return box_P{i}_total(&b) + add{i}_int(1, 2); }}')
        (pkg / f'pk{i}.c').write_text('\n'.join(lines) + '\n')
        names.append(f'pk{i}.c')
    return pkg, sorted(names)


def median_ms(fn, repeat):
    fn()
    times = []
    for _ in range(repeat):
        t0 = time.perf_counter()
        fn()
        times.append((time.perf_counter() - t0) * 1000)
    return statistics.median(times), min(times)


def run(args, cwd):
    r = subprocess.run(args, cwd=cwd, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"{' '.join(args)} failed in {cwd}: {r.stderr.strip()[:400]}")


def bench(n, funcs, repeat):
    work = Path(tempfile.mkdtemp(prefix='automod-bench-rename-'))
    try:
        pkg, names = write_package(work, n, funcs)
        lines = sum(len((pkg / f).read_text().splitlines()) for f in names)
        out = work / 'out'
        rename = lambda: (shutil.rmtree(out, ignore_errors=True), out.mkdir(),
                          run([exe, 'rename', '-o', str(out), 'lib'] + names, pkg))
        proj = work / 'proj'
        proj.mkdir()
        (proj / 'vendor').mkdir()
        shutil.copytree(pkg, proj / 'vendor' / 'foo')
        (proj / 'automod.conf').write_text('out=mod.h\nvendor.lib=vendor/foo\n')
        (proj / 'app.c').write_text('#define module app\n#define import (lib_box)\n#include "mod.h"\n'
                                    'int app_run(void) { return lib_pk1_use() + lib_pk2_use(); }\n')
        hub = lambda: run([exe, 'hub', 'app.c'], proj)
        # the hub on the copies alone, as local files: what the vendor step adds is the difference
        hub()  # writes the copies, which the plain run below uses
        plain = work / 'plain'
        plain.mkdir()
        (plain / 'automod.conf').write_text('out=mod.h\n')
        (plain / 'app.c').write_text((proj / 'app.c').read_text())
        for f in sorted((proj / '.automod' / 'vendor' / 'lib').glob('*.c')):
            shutil.copy(f, plain / f.name)
        copies = sorted(p.name for p in plain.glob('*.c') if p.name != 'app.c')
        hub_plain = lambda: run([exe, 'hub', 'app.c'] + copies, plain)
        rmed, rmin = median_ms(rename, repeat)
        hmed, hmin = median_ms(hub, repeat)
        pmed, pmin = median_ms(hub_plain, repeat)
        return {'files': n, 'lines': lines, 'rename_ms': rmed, 'rename_min_ms': rmin,
                'hub_vendor_ms': hmed, 'hub_vendor_min_ms': hmin,
                'hub_plain_ms': pmed, 'hub_plain_min_ms': pmin}
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--files', default='50,200,500')
    ap.add_argument('--funcs', type=int, default=8, help='functions per file')
    ap.add_argument('--repeat', type=int, default=3)
    ap.add_argument('--json')
    a = ap.parse_args()
    if not Path(exe).exists():
        raise SystemExit(f'{exe} not found: run make first')
    rows = [bench(int(n), a.funcs, a.repeat) for n in a.files.split(',')]
    print(f"machine: {platform.processor() or platform.machine()}, {platform.system()} {platform.release()}")
    print(f"{'files':>6} {'lines':>8} {'rename ms':>10} {'hub, copies ms':>15} {'hub+vendor ms':>14}"
          f" {'vendor cost ms':>15}")
    for r in rows:
        print(f"{r['files']:>6} {r['lines']:>8} {r['rename_ms']:>10.1f} {r['hub_plain_ms']:>15.1f} "
              f"{r['hub_vendor_ms']:>14.1f} {r['hub_vendor_ms'] - r['hub_plain_ms']:>15.1f}")
    if a.json:
        Path(a.json).write_text(json.dumps(rows, indent=1) + '\n')
        print(f'wrote {a.json}')


if __name__ == '__main__':
    sys.exit(main())
