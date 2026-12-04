"""typeof and __typeof__: a declaration or expression whose type is written as typeof(x) takes the type of x, before any
conversion, so the build's units have the type written in. The source keeps typeof. geo.c covers a variable (typeof(a)
is struct pt), qualifiers (typeof(limit) keeps const, typeof_unqual drops it), an expression (__typeof__(a.x + a.y) is
int), a pointer, a cast, and a file-scope declaration (gbase). tpl.c's template body has typeof(b->v), so each instance takes its own member's type. The
program prints 20 + 7 = 27 in the c11, builtin and monomorphized builds, and every unit and generated file compiles as
strict C99. An array's type has no C name (bad/arr.c), and an operand that doesn't resolve (bad/nosuch.c) stops the
build."""
import harness

PROJECT = None
MODULES = ['geo.c', 'tpl.c', 'app.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']


def refused(name, f, msg):
    r = harness.Project(None, name)
    r.write(f, harness.case('typeof_infer', 'bad', f).read_text())
    r.write('automod.conf', 'out=mod.h\n')
    r.hub(f, ok=False, msg=msg)


def run(p):
    if not harness.POSIX:
        raise harness.Skip("the typeof lowering reads the analyzer, which runs on POSIX systems only")
    for mode in ['c11', 'builtin', 'mono']:
        p.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n')
        for f in MODULES:
            p.write(f, harness.case('typeof_infer', f).read_text())
        p.hub(*MODULES)
        base = '.automod/mono/' if mode == 'mono' else '.automod/'
        srcs = sorted(p.path(base, 'units').glob('*.c')) + sorted(p.path(base, 'gen').glob('*.c'))
        srcs += [p.path(base, f) if mode == 'mono' else p.path(f) for f in ['app.c', 'run.c', 'geo.c']
                 if mode == 'mono' or not p.path('.automod/units', f).exists()]
        objs = []
        for f in srcs:
            rel = f.relative_to(p.dir).as_posix()
            obj = rel.replace('/', '_')[:-2] + '.o'
            p.cc(*STD, '-c', rel, '-o', obj)
            objs.append(obj)
        p.link('demo_' + mode, objs)
        got = p.output('demo_' + mode)
        p.check(got == '27', f'{mode}: the program should print 27, got {got!r}')
        p.note(f'{mode}: prints {got}')
    refused('typeof-arr', 'arr.c', 'has no C name')
    refused('typeof-nosuch', 'nosuch.c', "can't be inferred")
