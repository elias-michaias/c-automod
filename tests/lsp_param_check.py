#!/usr/bin/env python3
"""Drives `automod lsp` over a parametric-module project: an unsaved edit to the
template reaches its instances, and definitions of instance names point at the
template, not at a generated file. Runs in a scratch copy of tests/lsp_param."""
import json, os, shutil, subprocess, sys, tempfile
from pathlib import Path
from lspuri import from_uri


def header_text(mod_h):
    """mod.h and the module fragments beside it (mods/<name>.h), as one text."""
    mod_h = Path(mod_h)
    parts = [mod_h.read_text()]
    parts += [f.read_text() for f in sorted((mod_h.parent / 'mods').glob('*.h'))]
    return '\n'.join(parts)


repo = Path(__file__).resolve().parent.parent
exe = str(repo / ('automod.exe' if os.name == 'nt' else 'automod'))
work = tempfile.mkdtemp(prefix='automod-lsp-param-')
src = repo / 'tests' / 'lsp_param'
for name in ('vec.c', 'app.c', 'run.c', 'automod.conf', 'compile_flags.txt', 'types.h'):
    shutil.copy(src / name, work)

Path(work, 'vec_gone.c').write_text('/* automod: instance for mod.h, generated: do not edit */\n')
proc = subprocess.Popen([exe, 'lsp'], cwd=work, stdin=subprocess.PIPE,
                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
ids = [0]

def send(msg):
    body = json.dumps(msg).encode()
    proc.stdin.write(b'Content-Length: %d\r\n\r\n' % len(body) + body)
    proc.stdin.flush()

def read_msg():
    clen = None
    while True:
        line = proc.stdout.readline().strip()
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
    call('$/sync', None)

def uri(name):
    return (Path(work) / name).as_uri()

def definition(name, text, needle, word):
    lines = text.split('\n')
    ln = next(i for i, l in enumerate(lines) if needle in l)
    col = lines[ln].index(word)
    return call('textDocument/definition', {'textDocument': {'uri': uri(name)},
                                            'position': {'line': ln, 'character': col}})

failures = []

def expect(label, got, want_file, want_text, text_of):
    if not got:
        failures.append(label + ': no definition')
        print(f'FAIL {label}: no definition')
        return
    path = from_uri(got['uri'])
    line = got['range']['start']['line']
    src_line = text_of(os.path.basename(path)).split('\n')[line]
    ok = path.endswith(want_file) and want_text in src_line
    print(f"{'ok  ' if ok else 'FAIL'} {label}: {os.path.basename(path)}:{line + 1}")
    if not ok:
        failures.append(label)

init = call('initialize', {'processId': None, 'rootUri': Path(work).as_uri(), 'capabilities': {}})
assert init and init['capabilities']['definitionProvider'], init
notify('initialized', {})
header = header_text(Path(work, 'mod.h'))
assert 'vec_int_push' in header and 'vec_cstr_size' in header, 'instances missing from header'
assert not Path(work, 'vec_int.c').exists(), 'instances are in the header: no source is written'
assert not Path(work, 'vec_gone.c').exists(), 'the server should prune a stale instance source'

texts = {n: Path(work, n).read_text() for n in ('vec.c', 'app.c')}
app = texts['app.c']
expect('vec (the generated macro)', definition('app.c', app, 'vec(int) a', 'vec'),
       'vec.c', '#define module vec, (T: type)', lambda n: texts[n])
expect('vec_int_push', definition('app.c', app, 'vec_int_push(&a, 1)', 'vec_int_push'),
       'vec.c', 'int vec_push', lambda n: texts[n])

vec_new = texts['vec.c'] + '\nint vec_extra(const struct vec *v) { return v->len + 100; }\n'
call_line = next(l for l in app.split('\n') if 'vec_int_push(&a, 1)' in l)
indent = call_line[:len(call_line) - len(call_line.lstrip())]
app_new = app.replace(call_line, indent + 'vec_int_extra(&a);\n' + call_line)
texts['vec.c'] = vec_new
texts['app.c'] = app_new
notify('textDocument/didChange', {'textDocument': {'uri': uri('vec.c'), 'version': 2},
                                  'contentChanges': [{'text': vec_new}]})
notify('textDocument/didChange', {'textDocument': {'uri': uri('app.c'), 'version': 2},
                                  'contentChanges': [{'text': app_new}]})
assert 'vec_int_extra' in header_text(Path(work, 'mod.h')), 'unsaved template edit did not reach the header'
expect('vec_int_extra (unsaved template)', definition('app.c', app_new, 'vec_int_extra(&a)', 'vec_int_extra'),
       'vec.c', 'int vec_extra', lambda n: texts[n])

# unsaved edit to the instance line: a new instance appears in the header
app_inst = app_new.replace('int app_run(void) {', 'int app_run(void) {\n    struct vec(long) lg = {{0}, 0};')
texts['app.c'] = app_inst
notify('textDocument/didChange', {'textDocument': {'uri': uri('app.c'), 'version': 3},
                                  'contentChanges': [{'text': app_inst}]})
assert 'vec_long_size' in header_text(Path(work, 'mod.h')), 'unsaved template call did not reach the header'
print('ok   unsaved template call adds vec_long to the header')

call('shutdown', None)
send({'jsonrpc': '2.0', 'method': 'exit'})
proc.wait(timeout=10)
shutil.rmtree(work, ignore_errors=True)
if failures:
    print('FAILED:', ', '.join(failures))
    sys.exit(1)
print('lsp param checks passed')
