"""The output is strict C99: every unit and generated file compiles with -std=c99 -pedantic-errors. A template-only
file's unit is a translation unit with a declaration, not an empty one (tpl.c); a struct template's trailing ';' is
its own, not left in the unit (tpl.c, option.c); a typedef with its own body is the only typedef of its tag (pair.c),
and a struct template's typedef statement is the only one too (assoc.c); an enum's typedef follows its body (option.c).
The program prints 7 + 7 + 5 + 2 = 21."""
import harness

PROJECT = None
MODULES = ['tpl.c', 'pair.c', 'option.c', 'assoc.c', 'app.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    for f in MODULES:
        p.write(f, harness.case('c99_strict', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub(*MODULES)
    srcs = sorted(p.path('.automod/units').glob('*.c')) + sorted(p.path('.automod/gen').glob('*.c'))
    objs = []
    for f in srcs:
        rel = f.relative_to(p.dir).as_posix()
        obj = rel.replace('/', '_')[:-2] + '.o'
        p.cc(*STD, '-c', rel, '-o', obj)
        objs.append(obj)
    for f in ['app.c', 'run.c']:
        if not p.path('.automod/units', f).exists():
            p.cc(*STD, '-c', f, '-o', f[:-2] + '.o')
            objs.append(f[:-2] + '.o')
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '21', f'the program should print 21, got {got!r}')
    p.note('strict C99: no stray ;, no empty unit, no repeated typedef, enum typedef after its body')
