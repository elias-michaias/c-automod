#!/usr/bin/env python3
"""Drives `automod lsp` over stdio and checks definitions skip mod.h,
and that unsaved buffers are used when the header is regenerated."""
import json, os, subprocess, sys, tempfile
from lspuri import from_uri, to_uri


def header_text(mod_h):
    """mod.h and the module fragments beside it (mods/<name>.h), as one text."""
    folder = os.path.join(os.path.dirname(mod_h), 'mods')
    parts = [open(mod_h).read()]
    if os.path.isdir(folder):
        parts += [open(os.path.join(folder, f)).read()
                  for f in sorted(os.listdir(folder)) if f.endswith('.h')]
    return '\n'.join(parts)


repo = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
exe = 'automod.exe' if os.name == 'nt' else './automod'
out = os.path.join(tempfile.gettempdir(), 'automod-lsp', 'mod.h')
os.makedirs(os.path.dirname(out), exist_ok=True)
proc = subprocess.Popen([exe, 'lsp', '-o', out, 'example/c99/vec.c', 'example/c99/math_a.c',
                         'example/c99/math_b.c', 'example/c99/app.c', 'example/c99/geom_pt.c',
                         'example/c99/geom_seg.c', 'example/c99/counter.c', 'example/c99/stats.c',
                         'example/c99/mac.c', 'example/c99/main.c'],
                        cwd=repo, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
ids = [0]

def send(msg):
    body = json.dumps(msg).encode()
    proc.stdin.write(b'Content-Length: %d\r\n\r\n' % len(body) + body)
    proc.stdin.flush()

def read_msg():
    clen = None
    while True:
        line = proc.stdout.readline()
        if not line:
            raise SystemExit('server closed the pipe')
        line = line.strip()
        if not line:
            break
        if line.lower().startswith(b'content-length:'):
            clen = int(line.split(b':')[1])
    return json.loads(proc.stdout.read(clen))

def call(method, params):
    ids[0] += 1
    send({'jsonrpc': '2.0', 'id': ids[0], 'method': method, 'params': params})
    while True:
        m = read_msg()
        if m.get('id') == ids[0]:
            return m.get('result')

def notify(method, params):
    send({'jsonrpc': '2.0', 'method': method, 'params': params})
    sync()

def sync():
    # the server answers requests in order, so an unknown request is a barrier
    call('$/sync', None)

def uri(rel):
    return to_uri(os.path.join(repo, rel))

def find_line(text, needle):
    return next(i for i, l in enumerate(text.split('\n')) if needle in l)

def definition(rel, text, needle, word):
    ln = find_line(text, needle)
    col = text.split('\n')[ln].index(word)
    return call('textDocument/definition', {'textDocument': {'uri': uri(rel)},
                                             'position': {'line': ln, 'character': col}})

failures = []
unsaved = {}  # path -> buffer text the editor has, when it differs from disk

def expect(label, got, want_file, want_text):
    if not got:
        failures.append(f'{label}: no definition')
        return
    target = got['uri']
    line = got['range']['start']['line']
    path = from_uri(target)
    text = next((t for k, t in unsaved.items() if path.endswith(k)), None)
    if text is None:
        text = open(path).read()
    src = text.split('\n')[line]
    ok = target.endswith(want_file) and want_text in src and 'mod.h' not in target
    print(f"{'ok  ' if ok else 'FAIL'} {label}: {os.path.relpath(from_uri(target), repo)}:{line + 1}")
    if not ok:
        failures.append(label)

init = call('initialize', {'processId': None, 'rootUri': to_uri(repo), 'capabilities': {}})
assert init and init['capabilities']['definitionProvider'], init
notify('initialized', {})
assert os.path.exists(out), 'header was not generated'

app = open(os.path.join(repo, 'example/c99/app.c')).read()
notify('textDocument/didOpen', {'textDocument': {'uri': uri('example/c99/app.c'), 'languageId': 'c', 'version': 1, 'text': app}})
expect('math_f', definition('example/c99/app.c', app, 'math_f()', 'math_f'), 'math_a.c', 'int math_f')
expect('vec2_make', definition('example/c99/app.c', app, 'vec2_make(1, 2)', 'vec2_make'), 'vec.c', 'vec2_make')
expect('Pt', definition('example/c99/app.c', app, 'Pt p =', 'Pt'), 'geom_pt.c', 'struct Pt')
expect('pt_manhattan', definition('example/c99/app.c', app, 'pt_manhattan(p)', 'pt_manhattan'), 'geom_pt.c', 'pt_manhattan')
expect('VEC2_ZERO', definition('example/c99/app.c', app, 'VEC2_ZERO', 'VEC2_ZERO'), 'vec.c', 'define VEC2_ZERO')

# unsaved edit: a new function in vec.c, used from app.c, with nothing saved
vec = open(os.path.join(repo, 'example/c99/vec.c')).read()
vec_new = vec + '\nint vec2_unsaved(void) {\n    return 42;\n}\n'
notify('textDocument/didChange', {'textDocument': {'uri': uri('example/c99/vec.c'), 'version': 2},
                                  'contentChanges': [{'text': vec_new}]})
unsaved['example/c99/vec.c'] = vec_new
app_lines = app.split('\n')
at = find_line(app, 'pt_from_vec(a)')
app_lines.insert(at + 1, '  int unsaved = vec2_unsaved();')
app_new = '\n'.join(app_lines)
notify('textDocument/didChange', {'textDocument': {'uri': uri('example/c99/app.c'), 'version': 2},
                                  'contentChanges': [{'text': app_new}]})
expect('vec2_unsaved (unsaved buffers)', definition('example/c99/app.c', app_new, 'vec2_unsaved()', 'vec2_unsaved'),
       'vec.c', 'int vec2_unsaved')
assert 'vec2_unsaved' in header_text(out), 'regenerated header is missing the unsaved declaration'

call('shutdown', None)
send({'jsonrpc': '2.0', 'method': 'exit'})
proc.wait(timeout=10)
if failures:
    print('FAILED:', ', '.join(failures))
    sys.exit(1)
print('lsp checks passed')
