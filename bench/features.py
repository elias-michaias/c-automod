#!/usr/bin/env python3
"""Benchmark automod's features, and the C it produces.

Each scenario writes a project whose main count is N (the size), then measures:

  hub        wall time of `automod hub` (median and min), peak memory, header size
  compile    time to compile every file that isn't a template or signature with cc
             (this is the cost of header-only instances: each file that sees an
             instance compiles its own copy). A compile failure stops the run.
  lsp        with --lsp, time from an unsaved template edit to the reply that means
             the header is written (templates only)

Scenarios:

  plain       N modules, each importing the one before it (as bench/hub.py)
  templates   one template, N instances, used from about N/10 files
  functors    one functor, applied N times, each argument a module with Ordered
  signatures  N modules that each assert one signature with 5 functions
  dispatch    one template with 5 operations and N instances, dispatch=builtin

  python3 bench/features.py
  python3 bench/features.py --sizes 10,50,200 --scenarios templates,functors --lsp
  python3 bench/features.py --json features.json --label before

Compare two runs with bench/report.py.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402
import lsp  # noqa: E402
import synth  # noqa: E402

OPS = 5  # operations per template in the dispatch and signature scenarios


class Project:
    """What a generator wrote: the files `automod hub` reads, the files to compile,
    how many instances it asks for, and its line count."""

    def __init__(self, root):
        self.root = root
        self.inputs = []
        self.tus = []
        self.instances = 0
        self.lines = 0

    def add(self, name, text, compiled=False, hub=True):
        with open(os.path.join(self.root, name), 'w') as f:
            f.write(text)
        self.lines += text.count('\n')
        if hub:
            self.inputs.append(name)
        if compiled:
            self.tus.append(name)


def gen_plain(p, n):
    names, lines = synth.write_project(p.root, n, OPS * 4)
    p.inputs = list(names)
    p.tus = list(names)
    p.lines = lines


def gen_templates(p, n):
    p.add('types.h', '#ifndef TYPES_H\n#define TYPES_H\n' +
          ''.join(f'typedef int ty{i};\n' for i in range(n)) + '#endif\n', hub=False)
    p.add('tpl.c', '\n'.join([
        '#define module tpl(t: type)',
        '#include "mod.h" // IWYU pragma: keep',
        '#include "types.h" // IWYU pragma: keep',
        'struct tpl { t items[8]; int len; };',
        'int tpl_push(struct tpl *v, t x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }',
        'int tpl_size(const struct tpl *v) { return v->len; }',
        '']))
    fan = max(1, n // 10)
    uses = [[] for _ in range(fan)]
    for i in range(n):
        uses[i % fan].append(
            f'int use{i % fan}_f{i}(void) {{ tpl(ty{i}) a = {{{{0}}, 0}}; '
            f'return tpl_ty{i}_push(&a, 1) + tpl_ty{i}_size(&a); }}')
    for j in range(fan):
        body = ['#define module use%d' % j, '#define import (tpl)', '#include "mod.h"',
                '#include "types.h"'] + uses[j] + ['']
        p.add(f'use{j}.c', '\n'.join(body), compiled=True)
    p.instances = n


def gen_functors(p, n):
    p.add('ordered.c', '\n'.join([
        '#define signature Ordered',
        'typedef struct Ordered_t Ordered_t;',
        'int Ordered_compare(const Ordered_t *a, const Ordered_t *b);', '']))
    p.add('setS.c', '\n'.join([
        '#define signature SetS',
        'typedef struct SetS_t SetS_t;',
        'typedef struct SetS_elem SetS_elem;',
        'int SetS_insert(SetS_t *s, SetS_elem x);',
        'int SetS_size(const SetS_t *s);', '']))
    p.add('set.c', '\n'.join([
        '#define module Set(O: Ordered): SetS',
        '#include "mod.h" // IWYU pragma: keep',
        '#include <stdlib.h>',
        'struct Set_node { struct Set_node *next; O_t key; };',
        'typedef struct Set_node *Set_t;',
        'typedef O_t Set_elem;',
        'int Set_insert(Set_t *s, Set_elem x) {',
        '  Set_t *p = s;',
        '  while (*p && O_compare(&(*p)->key, &x) < 0) p = &(*p)->next;',
        '  if (*p && O_compare(&(*p)->key, &x) == 0) return 0;',
        '  { Set_t n = malloc(sizeof *n); if (!n) return 0; n->key = x; n->next = *p; *p = n; }',
        '  return 1;',
        '}',
        'int Set_size(const Set_t *s) { int n = 0; Set_t q; for (q = *s; q; q = q->next) n++; return n; }',
        '']))
    for i in range(n):
        # A file that asserts a signature doesn't include mod.h: `module` would expand to
        # `ord0: Ordered`, which breaks the gates mod.h builds from `module`.
        p.add(f'ord{i}.c', '\n'.join([
            f'#define module ord{i}: Ordered',
            f'typedef int ord{i}_t;',
            f'int ord{i}_compare(const ord{i}_t *a, const ord{i}_t *b) '
            '{ return *a < *b ? -1 : *a > *b; }',
            '']), compiled=True)
        p.add(f'use{i}.c', '\n'.join([
            f'#define module use{i}',
            f'#define import (Set, ord{i})',
            '#include "mod.h"',
            f'#define S{i} Set(ord{i})',
            f'int use{i}_run(void) {{ S{i}_t s = 0; S{i}_insert(&s, {i}); S{i}_insert(&s, 1); '
            f'return S{i}_size(&s); }}',
            '']), compiled=True)
    p.instances = n


def gen_signatures(p, n):
    p.add('sig.c', '\n'.join(
        ['#define signature Sig', 'typedef struct Sig_t Sig_t;'] +
        [f'int Sig_f{j}(const Sig_t *s);' for j in range(OPS)] + ['']))
    for i in range(n):
        body = [f'#define module m{i}: Sig', f'struct m{i}_s {{ int v; }};',
                f'typedef struct m{i}_s m{i}_t;']
        body += [f'int m{i}_f{j}(const m{i}_t *s) {{ return s->v + {j}; }}' for j in range(OPS)]
        p.add(f'm{i}.c', '\n'.join(body + ['']), compiled=True)


def gen_dispatch(p, n):
    p.add('types.h', '#ifndef TYPES_H\n#define TYPES_H\n' +
          ''.join(f'typedef int ty{i};\n' for i in range(n)) + '#endif\n', hub=False)
    p.add('automod.conf', DISPATCH_CONF, hub=False)
    body = ['#define module vec(t: type)', '#include "mod.h" // IWYU pragma: keep',
            '#include "types.h" // IWYU pragma: keep',
            'struct vec { t items[8]; int len; };']
    body += [f'int vec_op{j}(struct vec *v, t x) {{ return (int)x + {j} + v->len; }}'
             for j in range(OPS)]
    p.add('vec.c', '\n'.join(body + ['']))
    fan = max(1, n // 10)
    uses = [[] for _ in range(fan)]
    for i in range(n):
        for j in range(OPS):
            uses[i % fan].append(
                f'int use{i % fan}_{i}_{j}(void) {{ vec(ty{i}) a = {{{{0}}, 0}}; '
                f'return vec_op{j}(&a, 1); }}')
    for f in range(fan):
        body = [f'#define module use{f}', '#define import (vec)', '#include "mod.h"',
                '#include "types.h"'] + uses[f] + ['']
        p.add(f'use{f}.c', '\n'.join(body), compiled=True)
    p.instances = n


GENERATORS = {
    'plain': gen_plain,
    'templates': gen_templates,
    'functors': gen_functors,
    'signatures': gen_signatures,
    'dispatch': gen_dispatch,
}
DISPATCH_CONF = 'out=mod.h\ndispatch=builtin\n'


def compile_all(root, tus, cc):
    """Compile each file with cc -c. Returns the seconds it took, or exits on a failure."""
    total = 0.0
    for name in tus:
        argv = [cc, '-std=gnu11', '-O0', '-I', root, '-c', os.path.join(root, name),
                '-o', os.devnull]
        secs, _, rc, err = common.timed(argv)
        if rc != 0:
            sys.exit(f'{name} does not compile:\n{err.strip()}')
        total += secs
    return total


def measure(exe, root, p, repeat, compile_, cc):
    out = os.path.join(root, 'mod.h')
    paths = [os.path.join(root, f) for f in p.inputs]
    argv = [exe, 'hub', '-o', out, *paths]
    # automod reads automod.conf from the directory it runs in, as a user would
    prev = os.getcwd()
    os.chdir(root)
    try:
        common.timed(argv)  # warm-up, not counted
        samples, peaks = [], []
        for _ in range(repeat):
            secs, peak, rc, err = common.timed(argv)
            if rc != 0:
                sys.exit(f'automod failed:\n{err.strip()}')
            samples.append(secs)
            peaks.append(peak)
    finally:
        os.chdir(prev)
    row = {
        'files': len(p.inputs),
        'tus': len(p.tus),
        'instances': p.instances,
        'source_lines': p.lines,
        'header_bytes': os.path.getsize(out),
        'header_lines': common.count_lines(out),
        'hub_seconds': common.stats(samples),
        'peak_bytes': max(peaks) if peaks[0] is not None else None,
        'compile_seconds': None,
    }
    if compile_:
        row['compile_seconds'] = compile_all(root, p.tus, cc)
    return row


def lsp_edit(exe, root, path, edits):
    """Unsaved template edits, each answered when the header is written."""
    uri = os.path.join(root, path)
    srv = lsp.Server(exe, root)  # the server runs in root, so it reads root's automod.conf
    srv.request('initialize', {'processId': None, 'rootUri': lsp_uri(root), 'capabilities': {}})
    srv.notify('initialized', {})
    srv.barrier()
    base = common.read_text(uri)
    srv.notify('textDocument/didOpen', {'textDocument': {'uri': lsp_uri(uri), 'languageId': 'c',
                                                         'version': 1, 'text': base}})
    srv.barrier()
    secs = []
    for e in range(edits):
        text = base + f'\nint tpl_edit{e}(const void *v) {{ (void)v; return {e}; }}\n'
        t = time.perf_counter()
        srv.notify('textDocument/didChange', {'textDocument': {'uri': lsp_uri(uri), 'version': e + 2},
                                              'contentChanges': [{'text': text}]})
        srv.barrier()
        secs.append(time.perf_counter() - t)
    header = common.read_text(os.path.join(root, 'mod.h'))
    ok = f'tpl_ty0_edit{edits - 1}' in header if edits else True
    srv.close()
    return {'edit_seconds': common.stats(secs) if secs else None, 'edits_visible': ok}


def lsp_uri(path):
    return 'file://' + os.path.abspath(path) if not path.startswith('file://') else path


def git_label(repo):
    try:
        sha = subprocess.run(['git', 'rev-parse', '--short', 'HEAD'], cwd=repo,
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                             check=True).stdout.decode().strip()
        dirty = subprocess.run(['git', 'status', '--porcelain'], cwd=repo,
                               stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                               check=True).stdout.strip()
        return sha + ('+dirty' if dirty else '')
    except (OSError, subprocess.CalledProcessError):
        return 'unknown'


def main():
    ap = argparse.ArgumentParser(description='Benchmark automod features and their C output.')
    ap.add_argument('--exe', default=common.default_exe(), help='automod binary (default: ../automod)')
    ap.add_argument('--sizes', default='10,50', help='comma-separated sizes N')
    ap.add_argument('--scenarios', default=','.join(GENERATORS), help=','.join(GENERATORS))
    ap.add_argument('--repeat', type=int, default=3, help='timed hub runs per row')
    ap.add_argument('--no-compile', action='store_true', help='skip the C compile step')
    ap.add_argument('--cc', default=os.environ.get('CC', 'cc'), help='C compiler for the compile step')
    ap.add_argument('--lsp', action='store_true', help='also time template edits in the language server')
    ap.add_argument('--edits', type=int, default=10, help='unsaved edits per template row with --lsp')
    ap.add_argument('--label', help='name for this run in reports (default: git commit)')
    ap.add_argument('--workdir', help='where to write projects (default: a temp dir)')
    ap.add_argument('--json', help='also write the results to this file')
    args = ap.parse_args()

    exe = os.path.abspath(args.exe)
    if not os.path.exists(exe):
        sys.exit(f'no automod binary at {exe}; run `make` first')
    scenarios = args.scenarios.split(',')
    for s in scenarios:
        if s not in GENERATORS:
            sys.exit(f'unknown scenario {s!r}')
    sizes = [int(s) for s in args.sizes.split(',')]
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    result = {
        'label': args.label or git_label(repo),
        'machine': common.machine(),
        'binary_bytes': os.path.getsize(exe),
        'scenarios': {},
    }
    base = args.workdir or tempfile.mkdtemp(prefix='automod-features-')
    os.makedirs(base, exist_ok=True)
    print(f"label: {result['label']}   machine: {result['machine']}")
    print(f"{'scenario':<11} {'N':>5} {'files':>6} {'inst':>5} {'header':>10} "
          f"{'hub med ms':>11} {'peak':>9} {'compile s':>10} {'lsp edit ms':>12}")
    try:
        for name in scenarios:
            rows = []
            for n in sizes:
                root = os.path.join(base, f'{name}-{n}')
                os.makedirs(root, exist_ok=True)
                p = Project(root)
                p.add('automod.conf', 'out=mod.h\n', hub=False)
                GENERATORS[name](p, n)
                row = measure(exe, root, p, args.repeat, not args.no_compile, args.cc)
                row.update({'scenario': name, 'size': n})
                if args.lsp and name == 'templates':
                    row['lsp'] = lsp_edit(exe, root, 'tpl.c', args.edits)
                    if not row['lsp']['edits_visible']:
                        sys.exit(f'{name} {n}: the last unsaved edit is not in mod.h')
                rows.append(row)
                st = row['hub_seconds']
                peak = common.mib(row['peak_bytes']) if row['peak_bytes'] is not None else 'n/a'
                comp = f"{row['compile_seconds']:.2f}" if row['compile_seconds'] is not None else '-'
                lsp_ms = '-'
                if 'lsp' in row and row['lsp']['edit_seconds']:
                    lsp_ms = f"{row['lsp']['edit_seconds']['median'] * 1000:.1f}"
                print(f"{name:<11} {n:>5} {row['files']:>6} {row['instances']:>5} "
                      f"{common.kib(row['header_bytes']):>10} {st['median'] * 1000:>11.1f} "
                      f"{peak:>9} {comp:>10} {lsp_ms:>12}")
            result['scenarios'][name] = rows
    finally:
        if not args.workdir:
            shutil.rmtree(base, ignore_errors=True)

    if args.json:
        with open(args.json, 'w') as f:
            json.dump(result, f, indent=2)
        print(f'\nwrote {args.json}')


if __name__ == '__main__':
    main()
