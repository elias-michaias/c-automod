"""canonicalize= in automod.conf chooses the lowerings: a list of auto, typeof and gnu-expr (or all, the default, or none).
With canonicalize=auto the statement expression is not lowered: the module has no unit, and its source keeps the '({'
(compiled as gnu11, it prints 6). With the default the unit has no '({', and it compiles as strict C99. An unknown name
stops the build."""
import harness

PROJECT = None
MODULES = ['canon.c', 'run.c']
STD = ['-std=c99', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-I.']
GNU = ['-std=gnu11', '-I.']


def build(p, conf):
    p.write('automod.conf', 'out=mod.h\n' + conf)
    p.hub(*MODULES)


def run(p):
    if not harness.POSIX:
        raise harness.Skip("the lowerings read the analyzer, which runs on POSIX systems only")
    for f in MODULES:
        p.write(f, harness.case('canon_config', f).read_text())
    build(p, 'canonicalize=auto\n')
    p.check(not p.path('.automod', 'units', 'canon.c').exists(), 'auto alone should not make a unit for a statement expression')
    p.check('({' in p.read('canon.c'), 'the source should keep its statement expression')
    p.cc(*GNU, '-c', 'canon.c', '-o', 'canon_gnu.o')
    p.cc(*GNU, '-c', 'run.c', '-o', 'run_gnu.o')
    p.link('demo_gnu', ['canon_gnu.o', 'run_gnu.o'])
    got = p.output('demo_gnu')
    p.check(got == '6', f'canonicalize=auto: the program should print 6, got {got!r}')

    build(p, '')
    unit = p.read('.automod/units/canon.c')
    p.check('({' not in unit, 'the default should lower the statement expression:\n' + unit)
    objs = []
    for f in ['.automod/units/canon.c', 'run.c']:
        obj = f.replace('/', '_').replace('.c', '.o')
        p.cc(*STD, '-c', f, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    got = p.output('demo')
    p.check(got == '6', f'the default: the program should print 6, got {got!r}')

    p.write('automod.conf', 'out=mod.h\ncanonicalize=auto,bogus\n')
    r = p.hub(*MODULES, ok=False, msg='canonicalize takes a list')
