"""Generic functions composed, with the dispatch symbols inferring types at each call.

vec(T) has vec_first and vec_sum, and each reads its element through a dispatch symbol (option_some_,
vec_get_), so the generic body infers T from the data. stats(T) imports vec and option, and calls their dispatch
symbols (vec_sum_, option_unwrap_or_, vec_first_) from its own body, so a call of a stats function composes three
generic functions across two modules. app.c names each instance once, by an explicit call, and then calls the same
functions through their dispatch symbols, where the type comes from the argument. The explicit and the dispatch
results must agree, and both must equal the values worked out by hand.

The dispatch mode is c11 or builtin: with dispatch=off the program's dispatch calls don't exist.
"""
import harness

PROJECT = None
MODULES = ['option.c', 'vec.c', 'stats.c']
# app_run, by hand for xs = {5, 2, 9, 4}: vec_sum 20; the first element 5 (through vec_first_ and
# option_unwrap_or_, and through stats_first_or_); option_map to 10; vec_map doubled sums to 40; the mean 5.0
# times 4 is 20 (explicit and dispatch); the halves 2.5, 1, 4.5, 2 sum to 10.0, times 2 is 20
EXPECT = '20 5 5 10 40 20 20 5 20'
INSTANCES = ['option_int_some', 'vec_int_sum', 'vec_double_sum', 'vec_int_first', 'stats_int_first_or',
             'stats_int_mean']
MODES = [('c11', 'out=mod.h\ndispatch=c11\n'),
         ('builtin', 'out=mod.h\ndispatch=builtin\n'),
         ('c11 with fragments', 'out=mod.h\ndispatch=c11\nfragments=on\n')]


def run(p):
    orders = [MODULES + ['app.c', 'run.c'], ['run.c', 'app.c'] + list(reversed(MODULES))]
    for mode, conf in MODES:
        std = '-std=gnu99' if mode == 'builtin' else '-std=gnu11'
        p.write('automod.conf', conf)
        for f in MODULES + ['app.c', 'run.c']:
            p.write(f, harness.case('generic_compose', f).read_text())
        for order in orders:
            p.hub(*order)
            header = p.read('mod.h')
            for name in INSTANCES:
                p.check(name in header, f'{mode}: the header should have {name}')
            for f in ['app.c', 'run.c']:
                p.cc(std, '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
            p.link('demo', ['app.o', 'run.o'])
            got = p.output('demo')
            p.check(got == EXPECT, f'{mode} in the order {" ".join(order[:3])} ...: the program should print '
                    f'"{EXPECT}", got "{got}"')
            p.note(f'{mode} in the order {" ".join(order[:3])} ...: {EXPECT}')
