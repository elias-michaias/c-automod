"""Dispatch symbols with two arguments of the template's type: vec_join_(&a, &b) picks the instance from
the first argument, and the second must be the same instance, so a call that mixes vec(int) with vec(double)
doesn't compile, and neither does an argument of another shape. Each dispatch mode is checked, inline and with
templates=source, where each instance is compiled from its own file. The valid program prints 13."""
import harness

PROJECT = None
# (dispatch mode, flags, the instance sources to compile, or none for inline)
MODES = [
    ('c11', '', None),
    ('builtin', '', None),
    ('c11', 'templates=source\nfragments=on\n', ['.automod/gen/vec_int.c', '.automod/gen/vec_double.c']),
]


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode, extra, sources in MODES:
        name = f'cascade-{mode}' + ('-source' if sources else '')
        std = '-std=gnu99' if mode == 'builtin' else '-std=c11'
        q = harness.Project(harness.case('dispatch_cascade'), name)
        q.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n{extra}')
        q.hub('vec.c', 'app.c', 'run.c')
        objs = []
        for src in (sources or []):
            obj = src.split('/')[-1][:-2] + '.o'
            q.cc(std, '-I.', '-c', src, '-o', obj)
            objs.append(obj)
        for f in ['app.c', 'run.c']:
            q.cc(std, '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'] + objs)
        q.check(q.output('demo') == '13', f'{name} should print 13')
        # a mixed pair, and a wrong shape, match no instance: the hub refuses each at its call
        for bad in ('bad.c', 'shape.c'):
            b = harness.Project(harness.case('dispatch_cascade'), f'cascade-{mode}-{bad}')
            b.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n{extra}')
            b.write(bad, harness.case('dispatch_cascade', 'bad', bad).read_text())
            b.hub('vec.c', bad, ok=False, msg='no instance of vec_join_ takes these argument types')
        p.note(f'{name}: a mixed pair and a wrong shape are refused by the hub')
