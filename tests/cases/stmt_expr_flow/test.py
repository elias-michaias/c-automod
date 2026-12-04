"""A statement expression in an if head is hoisted before the if (its condition runs once there). In while, for and do
heads the loop is rewritten so the block runs each time the condition does: a while as while (1) { block; if (!cond)
break; body }, a for keeps its step in the header, so continue still runs it, and a do uses a first-pass flag, so
continue still reaches the condition. The program prints 1 2 2 8 3 4, and the unit compiles as strict C99 with
-pedantic-errors, with no '({' left."""
import harness

PROJECT = None
MODULES = ['flow.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("an operand's lowering reads the analyzer, which runs on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_flow', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/flow.c')
    p.check('({' not in unit, 'the unit should have no statement expression left:\n' + unit)
    objs = []
    for f in ['.automod/units/flow.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '1 2 2 8 3 4', f'the program should print 1 2 2 8 3 4, got {got!r}')
