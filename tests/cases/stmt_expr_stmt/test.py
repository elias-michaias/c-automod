"""A statement expression that stands alone as a statement, ({ BODY });, is lowered to the block { BODY } in the unit: no
'({' is left in it, and the wrapper's '(' ')' ';' and a __extension__ before it are gone. Its body's own statement
expressions are lowered too (the nested one). The lines keep their numbers, so a diagnostic points at the same line.
The program prints 109, and the unit compiles as strict C99 with -pedantic-errors."""
import harness

PROJECT = None
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


MODULES = ['stmt.c', 'run.c']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("a plain module's unit for its statement expressions is made on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_stmt', f).read_text())
    p.hub(*MODULES)
    unit = p.read('.automod/units/stmt.c')
    src = harness.case('stmt_expr_stmt', 'stmt.c').read_text()
    p.check('({' not in unit, 'the unit should have no statement expression left')
    p.check('__extension__' not in unit, 'the unit should have no __extension__ left')
    p.check(unit.count('\n') >= src.count('\n'), 'the unit should keep the source\'s lines')
    objs = []
    for f in ['.automod/units/stmt.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '109', f'the program should print 109, got {got!r}')
