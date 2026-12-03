"""A template's instance has its body in a view header that every importer compiles, and the statement expression in it
is lowered there: the view has no '({' left, and the program prints 14 (box_twice of 7 is 7 + 7). The view text is
compiled under -std=c99 -pedantic-errors with each module."""
import harness

PROJECT = None
MODULES = ['tpl.c', 'app.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_tpl', f).read_text())
    p.hub(*MODULES)
    views = [v for v in p.path('.automod', 'views').glob('*.h')]
    bad = [v.name for v in views if '({' in v.read_text()]
    p.check(not bad, f'the views should have no statement expression left: {bad}')
    objs = []
    for f in ['.automod/units/tpl.c', 'app.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '14', f'the program should print 14, got {got!r}')
