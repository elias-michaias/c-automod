#!/usr/bin/env python3
"""Render bench/features.py results as Markdown, and compare runs.

  python3 bench/report.py run.json                       # one run
  python3 bench/report.py before.json after.json         # after, against before
  python3 bench/report.py a.json b.json c.json --out REPORT.md

With several runs, the first is the baseline: each later run's value shows its change
from the baseline (+ is slower or bigger). Runs can be on different machines, but the
numbers only compare well on the same one; the report lists each run's machine.
"""
import argparse
import json
import sys

METRICS = [
    ('hub', 'hub median (ms)', lambda r: r['hub_seconds']['median'] * 1000, '{:.1f}'),
    ('compile', 'compile (s)', lambda r: r['compile_seconds'], '{:.2f}'),
    ('header', 'header (KiB)', lambda r: r['header_bytes'] / 1024, '{:.1f}'),
    ('peak', 'peak (MiB)', lambda r: (r['peak_bytes'] / (1024 * 1024)
                                      if r['peak_bytes'] is not None else None), '{:.1f}'),
    ('lsp', 'lsp edit (ms)', lambda r: (r['lsp']['edit_seconds']['median'] * 1000
                                        if r.get('lsp') and r['lsp']['edit_seconds'] else None),
     '{:.2f}'),
    # the cost of one instance: header-only instances are compiled into every file that sees them
    ('compile/inst', 'compile per instance (ms)',
     lambda r: (r['compile_seconds'] * 1000 / r['instances']
                if r['compile_seconds'] is not None and r['instances'] else None), '{:.2f}'),
    ('header/inst', 'header per instance (bytes)',
     lambda r: (r['header_bytes'] / r['instances'] if r['instances'] else None), '{:.0f}'),
]

NOTES = """## Notes

- **hub**: wall time of `automod hub` over the repeats, after one warm-up run. It includes process startup and file I/O.
- **compile**: `cc -std=gnu11 -O0 -c` of every file that isn't a template or a signature, summed. Each file that sees an instance compiles its own copy, so compile time grows with instances times the files that see them.
- **peak**: the automod process's peak resident memory, sampled about every 0.5 ms. Small runs are noisy.
- **lsp edit**: an unsaved template edit, from `didChange` until the server's reply, which means the header is written. Templates only.
- **per instance**: compile time and header bytes divided by the instance count (functor applications count as instances).
"""


def delta(base, value):
    if base in (None, 0) or value is None:
        return ''
    pct = (value - base) / base * 100
    return f' ({pct:+.0f}%)'


def load(path):
    with open(path) as f:
        return json.load(f)


def index(run):
    """(scenario, size) -> row, for one run."""
    out = {}
    for name, rows in run['scenarios'].items():
        for r in rows:
            out[(name, r['size'])] = r
    return out


def render(runs, title):
    lines = [f'# {title}', '']
    lines.append('| run | machine | binary |')
    lines.append('|---|---|---|')
    for r in runs:
        lines.append(f"| {r['label']} | {r['machine']} | {r['binary_bytes'] / 1024:.0f} KiB |")
    lines.append('')
    lines.append('The first run is the baseline. Later runs show their change from it in '
                 'parentheses: positive is slower or bigger.')
    lines.append('')

    indexes = [index(r) for r in runs]
    scenarios = []
    for r in runs:
        for name in r['scenarios']:
            if name not in scenarios:
                scenarios.append(name)
    for name in scenarios:
        keys = sorted({k for ix in indexes for k in ix if k[0] == name}, key=lambda k: k[1])
        present = [m for m in METRICS
                   if any(m[2](ix[k]) is not None for ix in indexes for k in keys if k in ix)]
        lines.append(f'## {name}')
        lines.append('')
        head = ['N', 'files', 'instances']
        for m in present:
            head += [f'{m[1]} {runs[i]["label"]}' for i in range(len(runs))]
        lines.append('| ' + ' | '.join(head) + ' |')
        lines.append('|' + '---|' * len(head))
        for k in keys:
            rows = [ix.get(k) for ix in indexes]
            base = rows[0]
            first = next((r for r in rows if r), None)
            if first is None:
                continue
            cells = [str(k[1]), str(first['files']), str(first['instances'])]
            for m in present:
                base_val = m[2](base) if base else None
                for i, r in enumerate(rows):
                    if r is None:
                        cells.append('-')
                        continue
                    v = m[2](r)
                    if v is None:
                        cells.append('-')
                    else:
                        txt = m[3].format(v)
                        cells.append(txt + ('' if i == 0 else delta(base_val, v)))
            lines.append('| ' + ' | '.join(cells) + ' |')
        lines.append('')
    lines.append(NOTES)
    return '\n'.join(lines) + '\n'


def main():
    ap = argparse.ArgumentParser(description='Render bench/features.py results as Markdown.')
    ap.add_argument('runs', nargs='+', help='JSON files from bench/features.py; the first is the baseline')
    ap.add_argument('--out', help='write the report here (default: stdout)')
    ap.add_argument('--title', default='automod benchmark report')
    args = ap.parse_args()
    runs = [load(p) for p in args.runs]
    text = render(runs, args.title)
    if args.out:
        with open(args.out, 'w') as f:
            f.write(text)
        print(f'wrote {args.out}')
    else:
        sys.stdout.write(text)


if __name__ == '__main__':
    main()
