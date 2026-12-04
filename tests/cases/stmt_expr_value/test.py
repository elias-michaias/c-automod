"""Statement expressions whose value is used in a plain way are lowered in the unit: an initializer (int r = ({...});)
becomes a declaration and a block that assigns it, a parenthesized one (int q = (({...}));) too, and a return returns
the block's last statement. A guard with an if inside the block works (its last statement is the value). The program
prints 204 0 7: value_pair(3) = ((3 + 1 + 1) ... see the test's comment in value.c, value_guard(-4) = 0 and value_guard(7) = 7.
The unit compiles as strict C99 with -pedantic-errors, and no '({' is left in it."""
import harness

PROJECT = None
MODULES = ['value.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("a plain module's unit for its statement expressions is made on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_value', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/value.c')
    p.check('({' not in unit, 'the unit should have no statement expression left')
    objs = []
    for f in ['.automod/units/value.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '204 0 7', f'the program should print 204 0 7, got {got!r}')
