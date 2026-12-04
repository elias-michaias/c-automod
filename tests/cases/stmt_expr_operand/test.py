"""A statement expression used as an operand (n + ({...}), a * ({...}), k + ({...})) is hoisted before its statement, as
a declaration of the value's type (from the analyzer) and a block that assigns it, and the expression becomes that
variable. The block's newlines become spaces, and the expression's own newlines stay, so the lines keep their numbers.
operand_sum(4) = 4 + 8 + 1 * 3 = 15 and operand_twice(4) = 5: the program prints '15 5', and the unit compiles as strict
C99 with -pedantic-errors, with no '({' left."""
import harness

PROJECT = None
MODULES = ['operand.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("an operand's lowering reads the analyzer, which runs on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_operand', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/operand.c')
    p.check('({' not in unit, 'the unit should have no statement expression left:\n' + unit)
    objs = []
    for f in ['.automod/units/operand.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '15 5', f'the program should print 15 5, got {got!r}')
