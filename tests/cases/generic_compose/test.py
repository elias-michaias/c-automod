"""Generic functions composed, with no explicit type arguments in the program.

vec(T) has vec_from, vec_first, vec_sum, and vec_map, and each reads its element through a dispatch symbol
(option_some_, vec_get_, the element's type), so the generic body infers T from the data. stats(T) imports vec and
option, and calls their dispatch symbols from its own body, so a stats function composes three generic functions
across two modules.

The program in app.c names no type: vec_from_ builds a vector from a C array, and its result is __auto_type, so the
type comes from the call's return type. Every later call is a dispatch symbol, and the analysis makes each
instance the calls need: vec(int) and vec(float) from the maps' callbacks, option(int) from the map of an option,
and stats(int) from stats_mean_. The results must equal the values worked out by hand.

The dispatch mode is c11 or builtin: with dispatch=off the program's dispatch calls don't exist.
"""
import harness

PROJECT = None
MODULES = ['option.c', 'vec.c', 'stats.c']
# app_run, by hand for xs = {5, 2, 9, 4}: the first element 5; the sum 20; the sum of the squares 25 + 4 + 81 + 16
# is 126; the halves 2.5, 1, 4.5, 2 sum to 10, times 2 is 20; the first element squared is 25; the mean 5 times 4
# is 20; the first element through stats_first_or_ is 5
EXPECT = '5 20 126 20 25 20 5'
INSTANCES = ['option_int_some', 'option_int_map_int', 'vec_int_from', 'vec_int_first', 'vec_int_sum',
             'vec_int_map_int', 'vec_int_map_float', 'vec_float_sum', 'vec_float_first', 'stats_int_first_or',
             'stats_int_mean']
MODES = [('c11', 'out=mod.h\ndispatch=c11\n'),
         ('builtin', 'out=mod.h\ndispatch=builtin\n'),
         ('c11 with fragments', 'out=mod.h\ndispatch=c11\nfragments=on\n')]

# A program with no type named at all: vec_from_ makes the vector, and every other call is a dispatch symbol
ONLY = '''#define module only
#define import (vec, stats)
#include "mod.h"
int only_run(int *out) {
    int xs[4] = {5, 2, 9, 4};
    __auto_type v = vec_from_(xs, 4);
    out[0] = stats_first_or_(&v, -1);
    out[1] = (int)(stats_mean_(&v) * 4);
    return 2;
}
'''
ONLY_RUN = '''#define module only_main
#define import (only)
#include "mod.h"
#include <stdio.h>
int main(void) {
    int out[2];
    only_run(out);
    printf("%d %d\\n", out[0], out[1]);
    return 0;
}
'''


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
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
    run_only(p)


def run_only(p):
    p.write('automod.conf', 'out=mod.h\ndispatch=c11\n')
    for f in ['option.c', 'vec.c', 'stats.c']:
        p.write(f, harness.case('generic_compose', f).read_text())
    p.write('only.c', ONLY)
    p.write('only_main.c', ONLY_RUN)
    p.hub('option.c', 'vec.c', 'stats.c', 'only.c', 'only_main.c')
    p.check('stats_int_first_or' in p.read('mod.h'), 'the dispatch calls should make stats(int)')
    for f in ['only.c', 'only_main.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('only_demo', ['only.o', 'only_main.o'])
    got = p.output('only_demo')
    p.check(got == '5 20', f'the dispatch-only program should print "5 20", got "{got}"')
    p.note('dispatch-only, no type named: prints 5 20')

