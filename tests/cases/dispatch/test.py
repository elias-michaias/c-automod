"""The explicit calls of a template work under every dispatch mode, and the setting doesn't change
them. Every call names its types: vec_push(int)(...), and an own type argument goes after the owner's,
vec_scale(double, float)(...). The program prints 43 in each mode."""
import harness

PROJECT = None
MODES = [('c11', '-std=c11'), ('builtin', '-std=gnu99'), ('off', '-std=c11')]


def run(p):
    for mode, std in MODES:
        q = harness.Project(harness.case('dispatch'), 'dispatch-' + mode)
        q.write('automod.conf', f'out=mod.h\ndispatch={mode}\n')
        q.hub('vec.c', 'app.c', 'run.c')
        for f in ['app.c', 'run.c']:
            q.cc(std, '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'])
        q.check(q.output('demo') == '43', f'dispatch={mode} should print 43')
