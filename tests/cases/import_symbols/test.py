"""import with symbols: vec::name picks one symbol, vec::{a, b} a few, vec::* all of a module, and
vec alone the whole module. An importer sees what it picks and what those need (their types, the
module's macros and includes), so a call to an unpicked name doesn't compile. Each config builds the same
program. Malformed lists, a missing symbol or module, and a template's symbol are refused."""
import itertools

import harness

PROJECT = 'tests/cases/import_symbols'
REFUSED = [
    (['vec.c', 'nosym.c'], 'import: module vec has no public symbol nosuch'),
    (['nomod.c'], 'import: no module nomod'),
    (['box.c', 'tmpl.c'], "import: box.box_make is a template's: import the template whole"),
    (['vec.c', 'emptygroup.c'], 'import: {} needs a name'),
    (['vec.c', 'openbrace.c'], 'import: a {} group is not closed'),
    (['vec.c', 'nosep.c'], 'import: after :: write *, a name, or {names}'),
    (['vec.c', 'dots.c'], 'one identifier'),
]


def run(p):
    for unity, fragments in itertools.product(['off', 'on'], ['off', 'on']):
        p.write('automod.conf', f'out=mod.h\nunity={unity}\nfragments={fragments}\n')
        for f in ['demo', 'mod.h']:
            if p.path(f).exists():
                p.path(f).unlink()
        p.hub('vec.c', 'math.c', 'gfx.c', 'app.c', 'bad.c', 'main.c')
        name = f'unity={unity} fragments={fragments}'
        flags = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c']
        p.cc(*flags, 'app.c', '-o', 'app.o')
        p.cc('-std=gnu11', '-I.', '-c', 'bad.c', '-o', 'bad.o', ok=False, msg='pop')
        for f in ['vec', 'math', 'gfx', 'main']:
            p.cc(*flags, f + '.c', '-o', f + '.o')
        p.link('demo', ['vec.o', 'math.o', 'gfx.o', 'app.o', 'main.o'])
        p.check(p.output('demo') == '108', f'{name}: the program should print 108')
        p.check('CMOD_IMP_app' in p.read('mod.h') or 'CMOD_IMP_vec' in p.read('mod.h'),
                f'{name}: the header should define the imports')
        p.note(f'import symbols: {name} ok')
    p.write('automod.conf', 'out=mod.h\n')
    for files, msg in REFUSED:
        p.hub(*files, ok=False, msg=msg)
    p.note('import symbols: refusals ok')
