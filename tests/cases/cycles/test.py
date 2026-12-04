"""Mutually referring templates: ring(T) and spoke(T) import each other, and each holds a pointer to the
other's instance. The header has both structs before any function, so either order of the modules works.
The program prints 6: ring_v(int) gives 1, spoke_w(int) gives 5."""
import harness

PROJECT = None
MODULES = ['ring.c', 'spoke.c', 'app.c', 'run.c']


def run(p):
    for order in [MODULES, list(reversed(MODULES))]:
        q = harness.Project(harness.case('cycles'), 'cycles-' + '-'.join(f[:2] for f in order))
        q.write('automod.conf', 'out=mod.h\n')
        q.hub(*order)
        for f in ['app.c', 'run.c']:
            q.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'])
        q.check(q.output('demo') == '6', f'the cycle program should print 6, in order {order}')
        p.note(f'the cycle builds in the order {" ".join(order)}')
