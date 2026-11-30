#!/usr/bin/env python3
"""Drives `automod lsp` over the module system's failures: a signature assertion that
doesn't match, a functor applied to a module that doesn't satisfy it, and a functor whose
output doesn't match its signature. Each is published as an automod diagnostic on the line
of the error, and a fixed file's diagnostics are cleared."""
import json, os, shutil, subprocess, sys, tempfile
from pathlib import Path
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

    def open(self, name, text):
        self.send({'jsonrpc': '2.0', 'method': 'textDocument/didOpen',
                   'params': {'textDocument': {'uri': (self.root / name).as_uri(), 'languageId': 'c',
                                               'version': 1, 'text': text}}})
        self.call('$/sync', None)

    def change(self, name, text, version):
        self.send({'jsonrpc': '2.0', 'method': 'textDocument/didChange',
                   'params': {'textDocument': {'uri': (self.root / name).as_uri(), 'version': version},
                              'contentChanges': [{'text': text}]}})
        self.call('$/sync', None)

    def diagnostics_for(self, name):
        """The latest diagnostics the server published for name, or None if it never did."""
        uri = (self.root / name).as_uri()
        last = None
        for m in self.notes:
            if m.get('method') == 'textDocument/publishDiagnostics' and same_file(m['params']['uri'], uri):
                last = m['params']['diagnostics']
        return last

    def close(self):
        self.call('shutdown', None)
        self.send({'jsonrpc': '2.0', 'method': 'exit'})
        self.proc.wait(timeout=10)


def workspace(files):
    root = tempfile.mkdtemp(prefix='automod-lsp-diag-')
    for dst, src in files.items():
        shutil.copy(src, Path(root, dst))
    Path(root, 'automod.conf').write_text('out=mod.h\n')
    return root


def expect_error(label, diags, line, needle):
    ok = bool(diags) and any(d['source'] == 'automod' and d['severity'] == 1 and
                             d['range']['start']['line'] == line - 1 and needle in d['message']
                             for d in diags)
    print(f"{'ok  ' if ok else 'FAIL'} {label}: {diags and diags[0]['message']!s} at line {line}")
    if not ok:
        failures.append(label)


def expect_clear(label, diags):
    ok = diags == []
    print(f"{'ok  ' if ok else 'FAIL'} {label}: cleared")
    if not ok:
        failures.append(label)


# 1. a signature assertion that doesn't match: the error is on the assertion
root = workspace({'ordered.c': repo / 'tests/sig/ordered.c', 'intord.c': repo / 'tests/sig/bad/missing.c'})
s = Server(root)
s.open('intord.c', (Path(root, 'intord.c')).read_text())
expect_error('signature assertion', s.diagnostics_for('intord.c'), 1, "does not define 'IntOrd_compare'")
s.change('intord.c', (repo / 'tests/sig/intord.c').read_text(), 2)
expect_clear('signature assertion fixed', s.diagnostics_for('intord.c'))
s.close()

# 2. a functor applied to a module that doesn't satisfy its signature: the error is on the application
fn = {n: repo / 'tests/functor' / n for n in ['ordered.c', 'setS.c', 'intord.c', 'set.c', 'other.c']}
fn['caller.c'] = repo / 'tests/functor/bad/argfail.c'
root = workspace(fn)
s = Server(root)
s.open('caller.c', Path(root, 'caller.c').read_text())
expect_error('functor argument', s.diagnostics_for('caller.c'), 4, "does not define 'Other_compare'")
s.close()

# 3. a functor whose output doesn't match its result signature: the error is on the functor's assertion
root = workspace({'ordered.c': repo / 'tests/functor/ordered.c', 'setS.c': repo / 'tests/functor/setS.c',
                  'incomplete.c': repo / 'tests/functor/bad/incomplete.c'})
s = Server(root)
s.open('incomplete.c', Path(root, 'incomplete.c').read_text())
expect_error('functor result', s.diagnostics_for('incomplete.c'), 1, "does not define the type 'Set2_t'")
s.close()

if failures:
    print(f'{len(failures)} failed')
    sys.exit(1)
print('lsp diagnostics: ok')
