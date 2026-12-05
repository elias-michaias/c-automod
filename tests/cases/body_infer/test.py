"""Dispatch calls inside instance bodies make the instances they need, in rounds until none is new.

pick_has(T) has a body that dispatches on its argument (option_some_), so pick_has(float) needs option(float),
which nothing names. wrap_go(T) has a body that dispatches to pick_has_, so wrap_go(float) needs pick_has(float).
The program names only wrap_go(float): round one makes pick_has(float) from wrap_go's body, round two makes
option(float) from pick_has's body. The program prints 1.
"""
import harness

PROJECT = None
MODULES = ['option.c', 'pick.c', 'wrap.c']
MODES = [('c11', 'out=mod.h\ndispatch=c11\n', 'gnu11'),
         ('builtin', 'out=mod.h\ndispatch=builtin\n', 'gnu99')]


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode, conf, std in MODES:
        p.write('automod.conf', conf)
        for f in MODULES + ['app.c', 'run.c']:
            p.write(f, harness.case('body_infer', f).read_text())
        p.hub(*MODULES, 'app.c', 'run.c')
        header = p.header()
        p.check('option_some_float' in header, f'{mode}: option(float) should come from pick\'s body')
        p.check('pick_has_float' in header, f'{mode}: pick_has(float) should come from wrap_go\'s body')
        for f in ['app.c', 'run.c']:
            p.cc(f'-std={std}', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        p.link('demo', ['app.o', 'run.o'])
        got = p.output('demo')
        p.check(got == '1', f'{mode}: the program should print 1, got "{got}"')
        p.note(f'{mode}: option(float) and pick(float) made by the bodies; prints {got}')
