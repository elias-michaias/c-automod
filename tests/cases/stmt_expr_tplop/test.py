"""A template's instance with statement expressions in operand and condition position (b->v + ({...}) and k > 0 &&
({...})) is analyzed as its own text, and rewritten in its source, so its views carry no '({'. box_mix(7, 3) = 7 + 6
+ 1 = 14 for the program: it prints 14, and the instance compiles under -std=c99 -pedantic-errors -Werror."""
import harness

PROJECT = None
MODULES = ['tpl.c', 'app.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("an operand's lowering reads the analyzer, which runs on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\n')
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_tplop', f).read_text())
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
