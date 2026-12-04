"""A statement expression that is the right operand of && or ||, or a branch of ?:, is hoisted into a guarded block: its
block runs only when the condition selects it (the condition must be pure, since it's evaluated twice). The program
prints 1 0 1 1 10 7 5 9 (&& and || give 0 or 1), and the unit compiles as strict C99 with -pedantic-errors, with no '({' left."""
import harness

PROJECT = None
MODULES = ['cond.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("an operand's lowering reads the analyzer, which runs on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_cond', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/cond.c')
    p.check('({' not in unit, 'the unit should have no statement expression left:\n' + unit)
    objs = []
    for f in ['.automod/units/cond.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '1 0 1 1 10 7 5 9', f'the program should print 1 0 1 1 10 7 5 9, got {got!r}')
