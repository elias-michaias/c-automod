"""Dispatch calls inside instance bodies make the instances they need, in rounds until none is new.

pick(T) has a body that dispatches on its argument (option_some_), so pick(float) needs option(float), which
nothing names. wrap(T) has a body that dispatches to pick (pick_has_), so wrap(float) needs pick(float). The
program names only wrap_go(float): round one makes pick(float) from wrap's body, round two makes option(float)
from pick's body. The program prints 1.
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
        header = p.read('mod.h')
        p.check('option_float_some' in header, f'{mode}: option(float) should come from pick\'s body')
        p.check('pick_float_has' in header, f'{mode}: pick(float) should come from wrap\'s body')
        for f in ['app.c', 'run.c']:
            p.cc(f'-std={std}', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        p.link('demo', ['app.o', 'run.o'])
        got = p.output('demo')
        p.check(got == '1', f'{mode}: the program should print 1, got "{got}"')
        p.note(f'{mode}: option(float) and pick(float) made by the bodies; prints {got}')
