"""A scripted client for `automod lsp`. It speaks LSP over the server's stdio, so a test can open
files, send edits, and read definitions and diagnostics as an editor does. It also has the URI
helpers: an editor encodes the colon of a Windows drive as %3A, and Path.as_uri() doesn't, so the
tests compare paths, not strings."""
import json
import os
import subprocess
from pathlib import Path
from urllib.parse import unquote, urlparse

import harness


def to_uri(path):
    return Path(path).as_uri()


def from_uri(uri):
    path = unquote(urlparse(uri).path)
    if os.name == 'nt' and len(path) > 2 and path[0] == '/' and path[2] == ':':
        path = path[1:]
    return os.path.normpath(path)


def same_file(a, b):
    return os.path.normcase(from_uri(a)) == os.path.normcase(from_uri(b))


def header_text(mod_h):
    """mod.h and the module fragments in .automod/mods, as one text."""
    mod_h = Path(mod_h)
    parts = [mod_h.read_text()]
    folder = mod_h.parent / '.automod' / 'mods'
    if folder.is_dir():
        parts += [f.read_text() for f in sorted(folder.glob('*.h'))]
    return '\n'.join(parts)


def find_line(text, needle):
    return next(i for i, line in enumerate(text.split('\n')) if needle in line)


def locations(result):
    """The locations of a definition result, as (path, line counted from 0). A result is one
    location, a list of them, or null."""
    if not result:
        return []
    items = result if isinstance(result, list) else [result]
    return [(from_uri(item['uri']), item['range']['start']['line']) for item in items]


def check_definition(label, result, want_file, want_text, texts=None):
    """Checks that the definition is one location, in a file whose path ends with want_file, on a
    line that contains want_text, and that it isn't in a generated header. texts maps a file's
    name to the text the editor has for it, when that differs from the file on disk."""
    locs = locations(result)
    if len(locs) != 1:
        raise harness.Check(f'{label}: expected one definition, got {len(locs)}')
    path, line = locs[0]
    posix = Path(path).as_posix()
    if 'mod.h' in Path(path).name or not posix.endswith(want_file):
        raise harness.Check(f'{label}: defined in {posix}, expected a file ending {want_file}')
    text = (texts or {}).get(Path(path).name)
    if text is None:
        text = Path(path).read_text()
    if want_text not in text.split('\n')[line]:
        raise harness.Check(f'{label}: line {line + 1} of {posix} should contain {want_text!r}')
    print(f'  {label}: {posix}:{line + 1}')


class Server:
    """`automod lsp`, started in root. Requests and notifications are read in order, so a request
    after an edit is a barrier: the server has handled the edit when the request is answered."""

    def __init__(self, root, args=('lsp',)):
        self.root = Path(root)
        self.proc = subprocess.Popen([harness.EXE, *args], cwd=str(self.root), stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.id = 0
        self.notes = []
        self.init = self.call('initialize', {'processId': None, 'rootUri': to_uri(self.root),
                                             'capabilities': {}})
        self.send({'jsonrpc': '2.0', 'method': 'initialized', 'params': {}})
        self.sync()  # the server has written the headers once this is answered

    def send(self, msg):
        body = json.dumps(msg).encode()
        self.proc.stdin.write(b'Content-Length: %d\r\n\r\n' % len(body) + body)
        self.proc.stdin.flush()

    def read(self):
        clen = None
        while True:
            line = self.proc.stdout.readline()
            if not line:
                raise harness.Check('the server closed its output')
            line = line.strip()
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

    def sync(self):
        self.call('$/sync', None)

    def open(self, name, text=None):
        text = (self.root / name).read_text() if text is None else text
        self.send({'jsonrpc': '2.0', 'method': 'textDocument/didOpen',
                   'params': {'textDocument': {'uri': to_uri(self.root / name), 'languageId': 'c',
                                               'version': 1, 'text': text}}})
        self.sync()

    def change(self, name, text, version=2):
        self.send({'jsonrpc': '2.0', 'method': 'textDocument/didChange',
                   'params': {'textDocument': {'uri': to_uri(self.root / name), 'version': version},
                              'contentChanges': [{'text': text}]}})
        self.sync()

    def definition(self, name, needle, word=None, text=None):
        """The definition of word, on the first line of the file (or of text, when the buffer is
        unsaved) that contains needle."""
        text = (self.root / name).read_text() if text is None else text
        line = find_line(text, needle)
        col = text.split('\n')[line].index(word or needle)
        return self.call('textDocument/definition', {'textDocument': {'uri': to_uri(self.root / name)},
                                                     'position': {'line': line, 'character': col}})

    def diagnostics_for(self, name):
        """The latest diagnostics the server published for name, or None if it never did."""
        last = None
        for m in self.notes:
            if m.get('method') == 'textDocument/publishDiagnostics' and \
                    same_file(m['params']['uri'], to_uri(self.root / name)):
                last = m['params']['diagnostics']
        return last

    def close(self):
        self.call('shutdown', None)
        self.send({'jsonrpc': '2.0', 'method': 'exit'})
        self.proc.wait(timeout=10)
