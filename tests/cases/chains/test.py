"""The chains: a dependency web of six templates, all of it instantiated, in both orders of the files.

The types: wrapped(T) holds a wrap(T) by value, which holds a vec(T) and an option(T); wrapped needs its
own option too, so one instance needs three others complete, across modules. node(T) and stack(T) are
self-referential and pointer-linked. The aliases: top_t is int through two typedefs, and instances are named
by the alias. The functions: a generic calling generic; recursion through a template (node_len, node_sum);
a manual recursion that builds node(U) from node(T) (node_map); a manual callback over a whole wrapped(T) that
instantiates wrap(U) and option(U), which instantiate vec(U). Each call is explicit (app_explicit) and through
the dispatch symbols (app_dispatch), and both must agree.

Two orders of the modules: the natural one, and the reverse, with app.c first. The hub must not depend on the
order it's given the files in.
"""
import harness

PROJECT = None
MODULES = ['vec.c', 'option.c', 'node.c', 'stack.c', 'wrap.c', 'wrapped.c', 'app.c', 'run.c']
# the values of app_explicit, by hand; the last one is wrap_count(int) + 10 * wrap_count(base_t) + 6
EXPECT = [1, 14, 1, 7, 7, 3, 6, 6, 9, 1, 3, 17]
# instances the chain makes, through copies and through the templates themselves
INSTANCES = ['wrapped_top_t', 'wrapped_float', 'wrap_top_t', 'wrap_float', 'wrap_base_t', 'wrap_int',
             'vec_top_t', 'vec_float', 'option_top_t', 'option_float', 'node_top_t', 'node_float',
             'stack_top_t', 'node_top_t_map_float', 'wrapped_top_t_map_float']
MODES = [('off', 'out=mod.h\ndispatch=off\n', MODULES),
         ('c11', 'out=mod.h\ndispatch=c11\n', ['app.c', 'run.c', 'wrapped.c', 'wrap.c', 'stack.c', 'node.c',
                                                 'option.c', 'vec.c']),
         ('builtin', 'out=mod.h\ndispatch=builtin\n', MODULES)]


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode, conf, order in MODES:
        q = harness.Project(harness.case('chains'), 'chains-' + mode)
        q.write('automod.conf', conf)
        q.hub(*order)
        header = q.read('mod.h')
        for name in INSTANCES:
            q.check(name in header, f'{mode}: the header should have {name}')
        std = '-std=gnu99' if mode == 'builtin' else '-std=gnu11'
        for f in ['app.c', 'run.c']:
            q.cc(std, '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'])
        lines = [l for l in q.output('demo').split('\n') if l]
        expect = [f'{i} {v}' for i, v in enumerate(EXPECT)]
        q.check(lines[:len(EXPECT)] == expect, f'{mode}: the results should be {EXPECT}, got {lines}')
        if mode != 'off':
            q.check(lines[len(EXPECT):] == ['dispatch agrees with explicit: yes'],
                    f'{mode}: the dispatch calls should agree with the explicit ones, got {lines}')
        p.note(f'{mode} in the order {" ".join(order)}: {len(EXPECT)} results, every instance named')
