#!/usr/bin/env python3
"""The language server with a vendored package: a project file that uses the prefixed names
has no diagnostics, go-to-definition on a vendored name lands in its copy, and opening a
file of the package itself adds nothing unprefixed to the header."""
import json, os, shutil, subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lspuri import same_file

repo = Path(__file__).resolve().parent.parent
exe = str(repo / ('automod.exe' if os.name == 'nt' else 'automod'))
failures = []


class Server:
    def __init__(self, root):
        self.root = Path(root)
        self.proc = subprocess.Popen([exe, 'lsp'], cwd=self.root, stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.id = 0
        self.notes = []
        self.call('initialize', {'processId': None, 'rootUri': self.root.as_uri(), 'capabilities': {}})
        self.send({'jsonrpc': '2.0', 'method': 'initialized', 'params': {}})

    def send(self, msg):
        body = json.dumps(msg).encode()
        self.proc.stdin.write(b'Content-Length: %d\r\n\r\n' % len(body) + body)
        self.proc.stdin.flush()

    def read(self):
        clen = None
        while True:
            line = self.proc.stdout.readline().strip()
            if not line:
                break
            if line.lower().startswith(b'content-length:'):
                clen = int(line.split(b':')[1])
        return json.loads(self.proc.stdout.read(clen))

    def call(self, method, params):
        self.id += 1
        self.send({'jsonrpc': '2.0', 'id': self.id, 'method': method, 'params': params})
        while True:
            m = self.read()
            if 'method' in m:
                self.notes.append(m)
            elif m.get('id') == self.id:
                return m.get('result')

    def open(self, name):
        self.send({'jsonrpc': '2.0', 'method': 'textDocument/didOpen',
                   'params': {'textDocument': {'uri': (self.root / name).as_uri(), 'languageId': 'c',
                                               'version': 1, 'text': (self.root / name).read_text()}}})
        self.call('$/sync', None)

    def diagnostics_for(self, name):
        uri = (self.root / name).as_uri()
        last = []
        for m in self.notes:
            if m.get('method') == 'textDocument/publishDiagnostics' and same_file(m['params']['uri'], uri):
                last = m['params']['diagnostics']
        return last

    def definition(self, name, needle):
        lines = (self.root / name).read_text().splitlines()
        ln = next(i for i, l in enumerate(lines) if needle in l)
        res = self.call('textDocument/definition', {'textDocument': {'uri': (self.root / name).as_uri()},
                                                    'position': {'line': ln, 'character': lines[ln].index(needle)}})
        if isinstance(res, dict):
            res = [res]
        return res or []

    def close(self):
        self.call('shutdown', None)
        self.send({'jsonrpc': '2.0', 'method': 'exit'})
        self.proc.wait(timeout=10)


def check(label, ok):
    print(f"{'ok  ' if ok else 'FAIL'} {label}")
    if not ok:
        failures.append(label)


work = tempfile.mkdtemp(prefix='automod-vendor-lsp-')
try:
    root = Path(work)
    shutil.copytree(repo / 'tests/vendor/pkg', root / 'vendor/foo')
    for f in (repo / 'tests/vendor/project').iterdir():
        shutil.copy(f, root / f.name)
    s = Server(root)
    s.open('app.c')
    s.open('vendor/foo/util.c')
    check('no diagnostics for the project file', s.diagnostics_for('app.c') == [])
    res = s.definition('app.c', 'lib_vec_int_push')
    want_line = next(i for i, l in enumerate((root / 'vendor/foo/vec.c').read_text().splitlines())
                     if 'int vec_push(' in l)
    check('definition of a vendored name lands in the package, on the line it is written',
          len(res) == 1 and res[0]['uri'].endswith('vendor/foo/vec.c') and
          res[0]['range']['start']['line'] == want_line)
    (root / 'pkgapp.c').write_text('#define module pkgapp\n#define import (package(lib))\n'
                                   '#include "mod.h"\nint pkgapp_f(void) { return lib_twice(2); }\n')
    s.open('pkgapp.c')
    check('a file that imports package(lib) has no diagnostics', s.diagnostics_for('pkgapp.c') == [])
    res = s.definition('pkgapp.c', 'lib_twice')
    want_line = next(i for i, l in enumerate((root / 'vendor/foo/util.c').read_text().splitlines())
                     if 'int twice(' in l)
    check('definition of a name from package(lib) lands in the package',
          len(res) == 1 and res[0]['uri'].endswith('vendor/foo/util.c') and
          res[0]['range']['start']['line'] == want_line)
    (root / 'pkgapp.c').unlink()
    header = (root / 'mod.h').read_text()
    check('an open file of the package adds no unprefixed name to the header',
          'twice(' not in header.replace('lib_twice(', '') and 'vec_push' not in header.replace('lib_vec', ''))
    s.close()

    # a project with no vendor, next to one that has: each project's config is its own
    other = root / 'plain'
    other.mkdir()
    (other / 'automod.conf').write_text('out=mod.h\n')
    (other / 'own.c').write_text('#define module own\n#include "mod.h"\nint own_f(void) { return 1; }\n')
    s = Server(root)
    s.open('vendor/foo/util.c')
    s.open('plain/own.c')
    check('a project without vendor builds next to one with it',
          'own_f' in (other / 'mod.h').read_text() if (other / 'mod.h').exists() else False)
    s.close()

    # a vendored folder that's missing fails that project's header, and nothing else: the
    # server keeps answering (on Windows, the build runs inside the server)
    broken = root / 'broken'
    broken.mkdir()
    (broken / 'automod.conf').write_text('out=mod.h\nvendor.gone=vendor/nowhere\n')
    (broken / 'own.c').write_text('#define module own\n#include "mod.h"\nint own_f(void) { return 1; }\n')
    s = Server(root)
    s.open('broken/own.c')
    s.open('app.c')
    res = s.definition('app.c', 'lib_vec_int_push')
    check('a missing vendored folder leaves the server answering',
          s.proc.poll() is None and len(res) == 1)
    # a project whose automod.conf is wrong: its error is reported, and the server goes on
    bad = root / 'badconf'
    bad.mkdir()
    (bad / 'automod.conf').write_text('out=mod.h\nbuild=gradle\n')
    (bad / 'own.c').write_text('#define module own\n#include "mod.h"\nint own_f(void) { return 1; }\n')
    s = Server(root)
    s.open('badconf/own.c')
    s.open('app.c')
    res = s.definition('app.c', 'lib_vec_int_push')
    check('a bad automod.conf leaves the server answering', s.proc.poll() is None and len(res) == 1)
    s.close()
finally:
    shutil.rmtree(work, ignore_errors=True)

if failures:
    print(f"{len(failures)} failed")
    sys.exit(1)
print('vendor lsp: ok')
