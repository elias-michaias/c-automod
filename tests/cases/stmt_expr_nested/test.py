"""A statement expression inside another one's block is lowered first, then the outer one, and an else if whose condition
has a statement expression gets its own block inside the else. nest_outer(4) = 4 + (4 + 2 * 3) = 14, and nest_elif
gives 1 for -1, 2 for 10, 3 for 3 and 3 for 6: the program prints '14 1 2 3 3', and the unit compiles as strict C99
with -pedantic-errors, with no '({' left."""
import harness

PROJECT = None
MODULES = ['nest.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("an operand's lowering reads the analyzer, which runs on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_nested', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/nest.c')
    p.check('({' not in unit, 'the unit should have no statement expression left:\n' + unit)
    objs = []
    for f in ['.automod/units/nest.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '14 1 2 3 3', f'the program should print 14 1 2 3 3, got {got!r}')
