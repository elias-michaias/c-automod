"""auto in a template's body and in a plain module's call to a template: each instance's auto declarations are typed for its own
arguments, in the header and in the generated files, and a plain module's auto takes a dispatch call's type.
vec_sum(int) sums the items with an auto total, and vec_last(int) returns an auto last item. The program prints 15 6 in
the c11, builtin and monomorphized builds, and every unit and generated file compiles as strict C99."""
import harness

PROJECT = None
MODULES = ['vec.c', 'app.c', 'run.c']
STD = ['-std=c99', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode in ['c11', 'builtin', 'mono']:
        p.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n')
        for f in MODULES:
            p.write(f, harness.case('auto_template', f).read_text())
        p.hub(*MODULES)
        base = '.automod/mono/' if mode == 'mono' else '.automod/'
        header = p.read(base + 'views/full.h')
        p.check('vec_int_' not in header or 'auto ' not in header.split('vec_sum_int')[-1].split('}')[0],
                f'{mode}: the instance should have no auto left')
        srcs = sorted(p.path(base, 'units').glob('*.c')) + sorted(p.path(base, 'gen').glob('*.c'))
        if mode == 'mono':
            srcs += [p.path(base, 'app.c'), p.path(base, 'run.c')]
        else:
            srcs += [p.path(f) for f in ['app.c', 'run.c'] if not p.path('.automod/units', f).exists()]
        objs = []
        for f in srcs:
            rel = f.relative_to(p.dir).as_posix()
            obj = rel.replace('/', '_')[:-2] + '.o'
            p.cc(*STD, '-c', rel, '-o', obj)
            objs.append(obj)
        p.link('demo_' + mode, objs)
        got = p.output('demo_' + mode)
        p.check(got == '15 6', f'{mode}: the program should print "15 6", got {got!r}')
        p.note(f'{mode}: prints {got}')
