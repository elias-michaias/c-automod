"""A statement expression inside a macro of a header the module includes: the invocations of the macros that hold one
are expanded in the unit (the build's -std, -D and -I are read from the build's flags), and the expansions are lowered
like any other. The program prints 0x3412 + 3 = 13333, and the unit has no '({' left, and it compiles as strict C99."""
import harness

PROJECT = None
MODULES = ['macros.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("a plain module's unit for its statement expressions is made on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in ['gnu.h'] + MODULES:
        p.write(f, harness.case('stmt_expr_macro', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/macros.c')
    p.check('({' not in unit, 'the unit should have no statement expression left:\n' + unit)
    objs = []
    for f in ['.automod/units/macros.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '13333', f'the program should print 13333, got {got!r}')
