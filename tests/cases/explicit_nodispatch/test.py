"""explicit_nodispatch: a manual function needs no dispatch, and its name is the same with or without it.
Without dispatch the call names the owner's type arguments first: option_map(int, float) is the copy of
option_map for an option(int) with the type float, made as option_int_map_float, and the macro
option_map(A1, B1) expands to it. With dispatch, option_map(float) takes one argument. A plain
operation works the same way: option_get(int)(&b) is option_int_get(&b). The program prints 17, as
explicit_manual does with dispatch."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    p.hub('option.c', 'app.c', 'run.c')
    p.check('option_int_map_float' in p.read('mod.h'), 'the copy should be in the header')
    p.check('#define option_map(A1, B1) option##_##A1##_map##_##B1' in p.read('mod.h'), 'the macro should be in the header')
    p.cc(*FLAGS, '-fsyntax-only', 'option.c')
    for f in ['app.c', 'run.c']:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'run.o'])
    p.check(p.output('demo') == '17', 'explicit_nodispatch should print 17')
