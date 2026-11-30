#!/usr/bin/env python3
"""Drives `automod lsp` over the signature, functor, dispatch, and fileid fixtures: each
name answers go-to-definition with its source line, and an unsaved edit to a functor's
template reaches the header and the definition. Runs in scratch copies of the fixtures."""
import json, os, shutil, subprocess, sys, tempfile
from pathlib import Path
from lspuri import from_uri

repo = Path(__file__).resolve().parent.parent
exe = str(repo / ('automod.exe' if os.name == 'nt' else 'automod'))
failures = []


class Server:
    def __init__(self, srcdir, files, conf):
        self.work = Path(tempfile.mkdtemp(prefix='automod-lsp-features-'))
        for f in files:
            shutil.copy(Path(srcdir, f), self.work)
        (self.work / 'automod.conf').write_text(conf)
        self.proc = subprocess.Popen([exe, 'lsp'], cwd=self.work, stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.id = 0
        self.call('initialize', {'processId': None, 'rootUri': self.work.as_uri(),
                                 'capabilities': {}})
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
            if m.get('id') == self.id:
                return m.get('result')

    def change(self, name, text, version):
        self.send({'jsonrpc': '2.0', 'method': 'textDocument/didChange',
                   'params': {'textDocument': {'uri': (self.work / name).as_uri(),
                                               'version': version},
                              'contentChanges': [{'text': text}]}})
        self.call('$/sync', None)

    def definition(self, name, text, needle, word):
        lines = text.split('\n')
        ln = next(i for i, l in enumerate(lines) if needle in l)
        col = lines[ln].index(word)
        got = self.call('textDocument/definition', {'textDocument': {'uri': (self.work / name).as_uri()},
                                                    'position': {'line': ln, 'character': col}})
        if not got:
            return None
        path = Path(from_uri(got['uri']))
        return path.name, got['range']['start']['line'], path.read_text()

    def close(self):
        self.call('shutdown', None)
        self.send({'jsonrpc': '2.0', 'method': 'exit'})
        self.proc.wait(timeout=10)


def expect(label, got, want_file, want_text, text_of=None):
    if not got:
        failures.append(label)
        print(f'FAIL {label}: no definition')
        return
    name, line, body = got
    if text_of is not None:
        body = text_of(name)
    src_line = body.split('\n')[line] if line < len(body.split('\n')) else ''
    ok = name == want_file and want_text in src_line
    print(f"{'ok  ' if ok else 'FAIL'} {label}: {name}:{line + 1}")
    if not ok:
        failures.append(label)


def fixture(name):
    return repo / 'tests' / name


# functors: an instance name answers with the template's operation; an alias answers with its #define
functor_files = ['ordered.c', 'setS.c', 'intord.c', 'set.c', 'other.c', 'app.c', 'main.c']
s = Server(fixture('functor'), functor_files, 'out=mod.h\n')
app = (s.work / 'app.c').read_text()
main = (s.work / 'main.c').read_text()
expect('functor instance (IntSet_insert)', s.definition('app.c', app, 'IntSet_insert(&s, 3)', 'IntSet_insert'),
       'set.c', 'int Set_insert(')
expect('functor instance type (IntSet_t)', s.definition('app.c', app, 'IntSet_t s', 'IntSet_t'),
       'set.c', 'typedef struct Set_node *Set_t;')
expect('functor alias (IntSet)', s.definition('app.c', app, '#define IntSet', 'IntSet'),
       'app.c', '#define IntSet Set(IntOrd)')
expect('module from another file (app_run)', s.definition('main.c', main, 'app_run()', 'app_run'),
       'app.c', 'int app_run(void) {')

# an unsaved edit to the functor's template: the new instance function reaches the header and
# its definition is the unsaved line
set_c = (s.work / 'set.c').read_text() + '\nint Set_extra(const Set_t *s) { return Set_size(s) * 10; }\n'
app_new = app.replace('return IntSet_size(&s);', 'return IntSet_extra(&s);')
s.change('set.c', set_c, 2)
s.change('app.c', app_new, 2)
if 'IntSet_extra' not in (s.work / 'mod.h').read_text():
    failures.append('unsaved functor edit reaches the header')
    print('FAIL unsaved functor edit: IntSet_extra missing from the header')
got = s.definition('app.c', app_new, 'return IntSet_extra', 'IntSet_extra')
expect('unsaved functor edit (IntSet_extra)', got, 'set.c', 'int Set_extra(', text_of=lambda n: set_c)
s.close()

# signatures: a module that satisfies a signature answers for the names it defines
s = Server(fixture('sig'), ['intord.c', 'ordered.c', 'sized.c', 'box.c', 'use.c', 'app.c', 'main.c'],
           'out=mod.h\n')
app = (s.work / 'app.c').read_text()
expect('signature-satisfying function (IntOrd_compare)',
       s.definition('app.c', app, 'IntOrd_compare(&a', 'IntOrd_compare'), 'intord.c', 'int IntOrd_compare(')
expect('signature-satisfying type (IntOrd_t)',
       s.definition('app.c', app, 'IntOrd_t a', 'IntOrd_t'), 'intord.c', 'typedef int IntOrd_t;')
s.close()

# dispatch: a forwarding name answers with the template's operation
s = Server(fixture('dispatch'), ['vec.c', 'types.h', 'app.c', 'run.c'], 'out=mod.h\ndispatch=builtin\n')
app = (s.work / 'app.c').read_text()
expect('dispatch forwarding (vec_push, int)',
       s.definition('app.c', app, 'n += vec_push(&a, 1)', 'vec_push'), 'vec.c', 'int vec_push(')
expect('dispatch forwarding (vec_push, double)',
       s.definition('app.c', app, 'n += vec_push(&b, 1.5)', 'vec_push'), 'vec.c', 'int vec_push(')
s.close()

# fileid: a struct defined in one file answers from that file
c99 = repo / 'example' / 'c99'
names = ['vec.c', 'geom_seg.c', 'geom_pt.c', 'math_a.c', 'math_b.c', 'counter.c', 'stats.c', 'mac.c',
         'app.c', 'main.c']
s = Server(c99, names, 'out=mod.h\n')
app = (s.work / 'app.c').read_text()
expect('fileid type (Pt)', s.definition('app.c', app, 'Pt p = pt_from_vec', 'Pt'), 'geom_pt.c', 'struct Pt {')
s.close()

if failures:
    print(f'{len(failures)} failed')
    sys.exit(1)
print('lsp features: ok')
