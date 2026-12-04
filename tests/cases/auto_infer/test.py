"""auto and __auto_type: a declaration whose type is its initializer's compiles as the concrete type. The build's unit has
the type written in, and the source keeps the keyword. geo.c has auto, __auto_type and const auto, and auto int keeps its
storage class. The program prints 18 (4 + 9 + 3 + 2) and 7: tpl.c's template body has an auto, and its instance is typed in the
header. A type with no C name (anon.c), a declaration with no initializer
(noinit.c) and an initializer that names an undeclared function (undeclared.c) stop the build."""
import harness

PROJECT = None
MODULES = ['geo.c', 'tpl.c', 'app.c']


def refused(name, files, msg):
    r = harness.Project(None, name)
    for f in files:
        r.write(f, harness.case('auto_infer', 'bad', f).read_text())
    r.write('automod.conf', 'out=mod.h\n')
    r.hub(*files, ok=False, msg=msg)


def run(p):
    if not harness.POSIX:
        raise harness.Skip("the auto lowering reads the analyzer, which runs on POSIX systems only")
    for f in MODULES:
        p.write(f, harness.case('auto_infer', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub(*MODULES)
    unit = p.read('.automod/units/geo.c')
    p.check('__auto_type' not in unit and 'auto a =' not in unit and 'const auto' not in unit,
            'the unit should have the types written in')
    p.check('struct pt a = ' in unit and 'const long c = 3L' in unit, 'a and c should take the initializers\' types')
    p.check('auto int k' in unit, 'auto int is a storage class, and stays as written')
    objs = []
    for u in sorted(p.path('.automod/units').glob('*.c')) + sorted(p.path('.automod/gen').glob('*.c')):
        p.cc('-std=c99', '-Wall', '-Wextra', '-Werror', '-I.', '-c', u.relative_to(p.dir).as_posix(), '-o', u.stem + '.o')
        objs.append(u.stem + '.o')
    p.cc('-std=c99', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.link('demo', ['app.o'] + objs)
    got = p.output('demo')
    p.check(got == '18 7', f'the program should print "18 7", got {got!r}')
    refused('auto-anon', ['anon.c'], 'has no C name')
    refused('auto-noinit', ['noinit.c'], 'needs an initializer')
    refused('auto-undeclared', ['undeclared.c'], "can't be inferred")
    refused('auto-tpl', ['tplanon.c', 'tplanon_use.c'], 'has no C name')
    p.note('the types are written into the units in strict C99; anonymous types, missing initializers and undeclared names are refused')
