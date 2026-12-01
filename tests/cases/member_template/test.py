"""member_template: a module file with a template member is two units. The module keeps the declarations
that don't depend on the template's parameter, here vec_banner, and the template gives vec(int) and its
functions to the modules that import module vec. The module's unit is written to .automod/units/vec.c, and
the build compiles that file, so its #line points at vec.c. The program prints 43 under every
combination of unity (on, off), fragments (on, off), and templates (inline, source)."""
import itertools
import shutil

import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    # the sources in LF, then in CRLF, as a Windows checkout has them: the same results
    for eol in ['\n', '\r\n']:
        for f in ['vec.c', 'app.c', 'run.c']:
            p.write(f, p.read(f).replace('\r\n', '\n').replace('\n', eol))
        for unity, fragments, templates in itertools.product(['off', 'on'], ['off', 'on'], ['inline', 'source']):
            shutil.rmtree(p.path('.automod'), ignore_errors=True)
            for f in ['mod.h', 'demo']:
                if p.path(f).exists():
                    p.path(f).unlink()
            p.write('automod.conf', f'out=mod.h\nunity={unity}\nfragments={fragments}\ntemplates={templates}\n'.replace('\n', eol))
            p.hub('vec.c', 'app.c', 'run.c')
            name = f'unity={unity} fragments={fragments} templates={templates}'
            unit = p.read('.automod/units/vec.c')
            p.check(harness.has_line(unit, '#line 1 "vec.c"'), f'{name}: the unit should point its lines at vec.c')
            p.check(harness.has_line(unit, '#include "../../mod.h"'), f'{name}: the unit should include the header')
            p.check('vec_banner' in unit and 'struct vec(T)' not in unit, f'{name}: the unit keeps only the module')
            if unity == 'on':
                objs = ['.automod/unity/group0.c']
            else:
                objs = ['app.c', 'run.c', '.automod/units/vec.c']
                if templates == 'source':
                    objs.append('.automod/gen/vec_int.c')
            built = []
            for src in objs:
                o = src.replace('/', '_') + '.o'
                p.cc(*FLAGS, '-c', src, '-o', o)
                built.append(o)
            p.link('demo', built)
            p.check(p.output('demo') == '43', f'{name}: member_template should print 43')
    # a module that loses its template member no longer has a unit
    shutil.rmtree(p.path('.automod'), ignore_errors=True)
    p.write('vec.c', '#define module vec\n#include "mod.h"\nint vec_banner(void) { return 42; }\n')
    p.hub('vec.c', 'app.c', 'run.c')
    p.check(not p.path('.automod/units/vec.c').exists(), 'the unit of a module that lost its member should be pruned')
