"""views: by default each module's header is a view of the full header, holding what the module can see, and mod.h only
picks it. views=off writes the full header in mod.h. Both layouts build the same program, which prints the same thing."""
import glob

import harness

PROJECT = 'tests/cases/source'
STD = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def build(p, conf):
    p.write('automod.conf', 'out=mod.h\n' + conf)
    p.hub('vec.c', 'app.c', 'main.c')
    units = sorted(glob.glob(str(p.path('.automod/units/*.c'))))
    objs = []
    for rel in [p.path(f).relative_to(p.dir).as_posix() for f in units] + ['app.c', 'main.c']:
        obj = rel[:-2].replace('/', '_') + '.o'
        p.cc(*STD, '-c', rel, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    return p.output('demo')


def run(p):
    on = build(p, '')
    stub = p.read('mod.h')
    full = p.read('.automod/views/full.h')
    p.check(p.path('.automod/views/app.h').exists(), 'the default should write a view per module')
    p.check('CMOD_VIEWM_app' in stub, 'mod.h should pick the views')
    p.check(len(stub) * 4 < len(full), 'mod.h should be a stub, not the header')
    p.check('vec_int_push(' not in stub, 'mod.h should not hold the declarations')
    p.note('views: on is the default, mod.h is a stub ok')

    off = build(p, 'views=off\n')
    p.check(not p.path('.automod/views').exists(), 'views=off should write no views')
    p.check('vec_int_push(' in p.read('mod.h'), 'views=off should write the full header in mod.h')
    p.check(on == off, f'both layouts should print the same: {on!r} vs {off!r}')
    p.note('views: off writes one header, same output ok')
