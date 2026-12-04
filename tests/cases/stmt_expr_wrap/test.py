"""A plain statement right after an else or a do gets braces when its statement expression is lowered, so the hoisted
block has a place to go: else r = n + ({...}); and do r = r + ({...}); while (...). wrap_f(2) = 2 and wrap_f(-3) = 0:
the program prints '2 0', and the unit compiles as strict C99 with -pedantic-errors, with no '({' left."""
import harness

PROJECT = None
MODULES = ['wrap.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("an operand's lowering reads the analyzer, which runs on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_wrap', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/wrap.c')
    p.check('({' not in unit, 'the unit should have no statement expression left:\n' + unit)
    objs = []
    for f in ['.automod/units/wrap.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '2 0', f'the program should print 2 0, got {got!r}')
