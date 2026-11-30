"""A trait family with two parameters, Conv(From, To), implemented by a template with two
parameters, box(T, U). Each instance is its own trait and type: Conv_int_float and
box_int_float. Needs c-trait's trait.h: set C_TRAIT_H to its path."""
import harness


def run(p):
    harness.c_trait(p)
    p.hub('conv.c', 'box.c', 'app.c', 'main.c')
    for f in ['app.c', 'main.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'main.o'])
    p.check(p.output('demo') == '72', 'the two-parameter trait program should print 72')
