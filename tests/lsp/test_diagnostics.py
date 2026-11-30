"""`automod lsp` over the module system's failures: a signature assertion that doesn't match, a functor
applied to a module that doesn't satisfy it, and a functor whose output doesn't match its signature.
Each is published as an automod diagnostic on the line of the error, and a fixed file's diagnostics
are cleared."""
import shutil

import harness
from client import Server

PROJECT = None


def workspace(files):
    """A project folder with the listed files (name -> source path), and a default automod.conf."""
    p = harness.Project(None, 'lsp-diagnostics')
    for name, src in files.items():
        shutil.copy(src, p.path(name))
    p.write('automod.conf', 'out=mod.h\n')
    return p


def expect_error(p, label, diags, line, needle):
    ok = bool(diags) and any(d['source'] == 'automod' and d['severity'] == 1 and
                             d['range']['start']['line'] == line - 1 and needle in d['message']
                             for d in diags)
    if not ok:
        shown = diags and diags[0]['message']
        raise harness.Check(f'{label}: expected an automod error on line {line} with {needle!r}, got {shown!r}')
    print(f'  {label}: {diags[0]["message"]} at line {line}')


def expect_clear(label, diags):
    if diags != []:
        raise harness.Check(f'{label}: the diagnostics should be cleared, are {diags}')
    print(f'  {label}: cleared')


def run(p):
    # 1. a signature assertion that doesn't match: the error is on the assertion
    w = workspace({'ordered.c': harness.case('sig', 'ordered.c'), 'intord.c': harness.case('sig', 'bad', 'missing.c')})
    s = Server(w.dir)
    s.open('intord.c', w.read('intord.c'))
    expect_error(w, 'signature assertion', s.diagnostics_for('intord.c'), 1, "does not define 'IntOrd_compare'")
    s.change('intord.c', harness.case('sig', 'intord.c').read_text(), 2)
    expect_clear('signature assertion fixed', s.diagnostics_for('intord.c'))
    s.close()

    # 2. a functor applied to a module that doesn't satisfy its signature: the error is on the application
    fn = {n: harness.case('functor', n) for n in ['ordered.c', 'setS.c', 'intord.c', 'set.c', 'other.c']}
    fn['caller.c'] = harness.case('functor', 'bad', 'argfail.c')
    w = workspace(fn)
    s = Server(w.dir)
    s.open('caller.c', w.read('caller.c'))
    expect_error(w, 'functor argument', s.diagnostics_for('caller.c'), 4, "does not define 'Other_compare'")
    s.close()

    # 3. a functor whose output doesn't match its result signature: the error is on the functor's own line
    w = workspace({'ordered.c': harness.case('functor', 'ordered.c'), 'setS.c': harness.case('functor', 'setS.c'),
                   'incomplete.c': harness.case('functor', 'bad', 'incomplete.c')})
    s = Server(w.dir)
    s.open('incomplete.c', w.read('incomplete.c'))
    expect_error(w, 'functor result', s.diagnostics_for('incomplete.c'), 1, "does not define the type 'Set2_t'")
    s.close()
