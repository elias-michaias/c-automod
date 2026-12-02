"""__auto_type: a local takes its type from its initializer, so a value from a plain module's function needs no
type name at the call site. The dispatch symbols then infer the rest from it: vec_sum_ and stats_first_or_ read
the vector's type. The program prints 30 and 3."""
import harness

PROJECT = None
MODULES = ['option.c', 'vec.c', 'stats.c', 'data.c', 'app.c', 'run.c']


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode, conf in [('c11', 'out=mod.h\ndispatch=c11\n'), ('builtin', 'out=mod.h\ndispatch=builtin\n')]:
        std = '-std=gnu99' if mode == 'builtin' else '-std=gnu11'
        p.write('automod.conf', conf)
        for f in ['data.c', 'app.c', 'run.c']:
            p.write(f, harness.case('auto_type', f).read_text())
        for f in ['option.c', 'vec.c', 'stats.c']:
            p.write(f, harness.case('generic_compose', f).read_text())
        p.hub(*MODULES)
        for f in ['app.c', 'run.c', 'data.c']:
            p.cc(std, '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        p.link('demo', ['app.o', 'run.o', 'data.o'])
        got = p.output('demo')
        p.check(got == '30 3', f'{mode}: the program should print "30 3", got "{got}"')
        p.note(f'{mode}: prints {got}')
