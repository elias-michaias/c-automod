"""The dispatch symbols: NAME_ picks the instance from the types of the arguments that are the template's,
in argument order, and each dispatch=c11 and dispatch=builtin program prints 43. With dispatch=off no
symbol is written, so the program must not compile. Calls that name their types, such as
vec_scale(double, float)(...), work in every mode."""
import harness

PROJECT = None
MODES = [('c11', '-std=c11'), ('builtin', '-std=gnu99'), ('off', '-std=c11')]


def run(p):
    for mode, std in MODES:
        q = harness.Project(harness.case('dispatch'), 'dispatch-' + mode)
        q.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n')
        q.hub('vec.c', 'app.c', 'run.c')
        if mode == 'off':
            q.cc(std, '-I.', '-c', 'app.c', '-o', 'app.o', ok=False)
            p.note('dispatch=off: no dispatch symbols, as configured')
            continue
        for f in ['app.c', 'run.c']:
            q.cc(std, '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'])
        q.check(q.output('demo') == '43', f'dispatch={'builtin' if mode == 'mono' else mode} should print 43')
