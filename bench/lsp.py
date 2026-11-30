#!/usr/bin/env python3
"""Benchmark `automod lsp` on generated projects.

Starts a server per project size and times the requests an editor sends:
startup, the first generation (`initialized`), a series of unsaved edits
(`didChange`), and go-to-definition. The server handles requests in order and
regenerates synchronously, so the reply to a `didChange` barrier means the
header has been written. Definition answers are checked, not just timed.

  python3 bench/lsp.py
  python3 bench/lsp.py --sizes 50,200 --edits 100 --json lsp.json
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402
import synth  # noqa: E402


class Server:
    def __init__(self, exe, root):
        self.p = subprocess.Popen([exe, 'lsp'], cwd=root, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.next_id = 0

    def _send(self, msg):
        body = json.dumps(msg).encode()
        self.p.stdin.write(b'Content-Length: %d\r\n\r\n' % len(body) + body)
        self.p.stdin.flush()

    def _read(self):
        clen = None
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise SystemExit('automod lsp closed the pipe')
            line = line.strip()
            if not line:
                break
            if line.lower().startswith(b'content-length:'):
                clen = int(line.split(b':')[1])
        return json.loads(self.p.stdout.read(clen))

    def request(self, method, params):
        self.next_id += 1
        rid = self.next_id
        self._send({'jsonrpc': '2.0', 'id': rid, 'method': method, 'params': params})
        while True:
            m = self._read()
            if m.get('id') == rid:
                return m.get('result')

    def notify(self, method, params):
        self._send({'jsonrpc': '2.0', 'method': method, 'params': params})

    def barrier(self):
        # An unknown request is answered after everything before it has run.
        self.request('$/sync', None)

    def close(self):
        self.request('shutdown', None)
        self.notify('exit', None)
        self.p.wait(timeout=10)


def run_size(exe, base, n, decls, edits):
    root = os.path.join(base, f'n{n}')
    synth.write_project(root, n, decls)
    with open(os.path.join(root, 'automod.conf'), 'w') as f:
        f.write('out=mod.h\n')
    root_uri = Path(root).as_uri()

    t = time.perf_counter()
    srv = Server(exe, root)
    srv.request('initialize', {'processId': None, 'rootUri': root_uri, 'capabilities': {}})
    startup = time.perf_counter() - t

    t = time.perf_counter()
    srv.notify('initialized', {})
    srv.barrier()
    first = time.perf_counter() - t

    hdr = os.path.join(root, 'mod.h')
    if not os.path.exists(hdr):
        sys.exit(f'no mod.h written for {n} modules')

    base_path = os.path.join(root, 'm0.c')
    base_text = common.read_text(base_path)
    uri0 = Path(base_path).as_uri()
    srv.notify('textDocument/didOpen', {'textDocument': {'uri': uri0, 'languageId': 'c',
                                                         'version': 1, 'text': base_text}})
    srv.barrier()

    edit_secs = []
    for e in range(edits):
        text = base_text + f'\nint m0_edit{e}(void) {{ return {e}; }}\n'
        t = time.perf_counter()
        srv.notify('textDocument/didChange', {'textDocument': {'uri': uri0, 'version': e + 2},
                                              'contentChanges': [{'text': text}]})
        srv.barrier()
        edit_secs.append(time.perf_counter() - t)
    if edits and f'm0_edit{edits - 1}' not in common.read_text(hdr):
        sys.exit('the last unsaved edit is missing from mod.h')

    def_secs, def_ok = [], 0
    if n >= 2:
        caller = os.path.join(root, f'm{n - 1}.c')
        lines = common.read_text(caller).split('\n')
        word = f'm{n - 2}_f0'
        ln = next(i for i, l in enumerate(lines) if f'{word}(' in l)
        col = lines[ln].index(word)
        params = {'textDocument': {'uri': Path(caller).as_uri()},
                  'position': {'line': ln, 'character': col}}
        for _ in range(edits or 1):
            t = time.perf_counter()
            got = srv.request('textDocument/definition', params)
            def_secs.append(time.perf_counter() - t)
            if got and got['uri'].endswith(f'm{n - 2}.c') and 'mod.h' not in got['uri']:
                def_ok += 1

    srv.close()
    return {
        'modules': n,
        'startup_seconds': startup,
        'first_generation_seconds': first,
        'edit_seconds': common.stats(edit_secs) if edit_secs else None,
        'definition_seconds': common.stats(def_secs) if def_secs else None,
        'definition_correct': [def_ok, len(def_secs)],
        'header_bytes': os.path.getsize(hdr),
    }


def ms(x):
    return f'{x * 1000:.2f}'


def main():
    ap = argparse.ArgumentParser(description='Benchmark automod lsp.')
    ap.add_argument('--exe', default=common.default_exe(), help='automod binary (default: ../automod)')
    ap.add_argument('--sizes', default='10,50,200', help='comma-separated module counts')
    ap.add_argument('--decls', type=int, default=20, help='functions per module')
    ap.add_argument('--edits', type=int, default=50, help='unsaved edits per size')
    ap.add_argument('--workdir', help='where to write projects (default: a temp dir, removed afterwards)')
    ap.add_argument('--json', help='also write the raw results to this file')
    args = ap.parse_args()

    exe = os.path.abspath(args.exe)
    if not os.path.exists(exe):
        sys.exit(f'no automod binary at {exe}; run `make` first')
    sizes = [int(s) for s in args.sizes.split(',')]

    base = args.workdir or tempfile.mkdtemp(prefix='automod-bench-lsp-')
    os.makedirs(base, exist_ok=True)
    result = {'machine': common.machine(), 'binary_bytes': os.path.getsize(exe), 'runs': []}
    try:
        print(f"machine: {result['machine']}")
        print(f"binary: {common.kib(result['binary_bytes'])}")
        print()
        print(f"{'modules':>7} {'startup ms':>11} {'first gen ms':>13} "
              f"{'edit ms med':>12} {'edit ms p95':>12} {'def ms med':>11} {'def ok':>7}")
        for n in sizes:
            row = run_size(exe, base, n, args.decls, args.edits)
            result['runs'].append(row)
            e = row['edit_seconds'] or {}
            d = row['definition_seconds'] or {}
            ok, total = row['definition_correct']
            print(f"{n:>7} {ms(row['startup_seconds']):>11} {ms(row['first_generation_seconds']):>13} "
                  f"{ms(e.get('median', 0)):>12} {ms(e.get('p95', 0)):>12} "
                  f"{ms(d.get('median', 0)):>11} {ok}/{total}")
    finally:
        if not args.workdir:
            shutil.rmtree(base, ignore_errors=True)

    if args.json:
        with open(args.json, 'w') as f:
            json.dump(result, f, indent=2)
        print(f'\nwrote {args.json}')


if __name__ == '__main__':
    main()
