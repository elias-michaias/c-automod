"""Forwarding macros under each dispatch mode. With a working mode the program prints 35: the
instance is picked by the argument whose type is the template (first, second, by value, or
by pointer). With dispatch=off the macros must not exist, so the program must not compile."""
import harness

PROJECT = None
MODES = [('c11', '-std=c11'), ('builtin', '-std=gnu99'), ('off', '-std=c11')]


def run(p):
    for mode, std in MODES:
        q = harness.Project(harness.case('dispatch'), 'dispatch-' + mode)
        q.write('automod.conf', f'out=mod.h\ndispatch={mode}\n')
        q.hub('vec.c', 'app.c', 'run.c')
        if mode == 'off':
            q.cc(std, '-I.', '-c', 'app.c', '-o', 'app.o', ok=False)
            p.note('dispatch=off: no forwarding macros, as configured')
            continue
        for f in ['app.c', 'run.c']:
            q.cc(std, '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'])
        q.check(q.output('demo') == '35', f'dispatch={mode} should print 35')
