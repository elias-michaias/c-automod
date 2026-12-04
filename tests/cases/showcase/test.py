"""The showcase of generics: vec(T), option(T), pair(T, U), and trio(T, U, V), with every call written two ways.

app_explicit names every type argument: vec_fold(int, int)(&v, 0, add_i). app_dispatch, in the dispatch modes,
makes the same calls through the dispatch symbols, which read the types from the arguments (a callback's
return type fixes its own type argument). The functions cover: one type (vec_push, vec_sum); recursion
(vec_sum_from calls itself, vec_fold_from carries its own U through the recursion); a generic calling generic
functions (vec_sum calls vec_sum_from); a callback taking T to produce U, returning another instance (vec_map,
option_map, pair_remap); a parametric type from a shape and a raw U (vec_fill, option_from); two and three
parameters (pair_make, trio_make); and a callback over three owners and an own type (trio_pick).

The program prints the 15 results of app_explicit. In the dispatch modes it also checks that app_dispatch agrees.
"""
import harness

PROJECT = None
MODULES = ['vec.c', 'option.c', 'pair.c', 'trio.c', 'app.c', 'run.c']
# the values app_explicit computes, by hand: the sizes, the sums, the folds, the callbacks, the parametrics
EXPECT = [5, 3, 15, 12, 15, 114, 15, 25, 1, 7, 42, 9, 3, 9, 6, 9, 3]
# instances made by the templates and their copies, each named in the header
INSTANCES = ['vec_fold_from_int_int', 'vec_fold_float_float', 'vec_sum_double', 'vec_map_int_float',
             'option_map_int_float', 'option_from_int_long', 'pair_remap_int_float_long',
             'trio_pick_int_float_long_double', 'pair_swap_int_float', 'pair_swap_float_int']
MODES = [('off', '-std=c11'), ('c11', '-std=c11'), ('builtin', '-std=gnu99')]


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode, std in MODES:
        q = harness.Project(harness.case('showcase'), 'showcase-' + mode)
        q.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n')
        q.hub(*MODULES)
        header = q.header()
        for name in INSTANCES:
            q.check(name in header, f'dispatch={'builtin' if mode == 'mono' else mode}: the header should have {name}')
        for f in ['app.c', 'run.c']:
            q.cc(std, '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'])
        lines = [l for l in q.output('demo').split('\n') if l]
        expect = [f'{i} {v}' for i, v in enumerate(EXPECT)]
        q.check(lines[:len(EXPECT)] == expect, f'dispatch={'builtin' if mode == 'mono' else mode}: the results should be {EXPECT}, got {lines}')
        if mode != 'off':
            q.check(lines[len(EXPECT):] == ['dispatch agrees with explicit: yes'],
                    f'dispatch={'builtin' if mode == 'mono' else mode}: the dispatch calls should agree with the explicit ones, got {lines}')
        p.note(f'dispatch={'builtin' if mode == 'mono' else mode}: 15 results, every instance named')
