"""Generic functions composed by module composition, and held to signatures.

monoid.c declares the signature Monoid. Sum and MaxI assert it, and each function they define is what a
functor body calls through the names M_t, M_empty, and M_append. Fold(M) folds a sequence under any monoid;
Scan(M) returns the running fold as a template instance, vec(M_t), so a functor uses a template with its
argument's type; Pairs(A, B) is a monoid built from two, and it asserts Monoid for its own result.

The program composes them: Fold(SumMax), a functor applied to an instance of another functor; Scan(Sum)
with its vec(Sum_t) result fed to the template's vec_map; and the functors' own instances, exported by name
through app.c. Each program run is checked against values worked out by hand. The bad/ cases are the ways
a signature is broken, each refused with its message: a function of the wrong shape, a missing function, an
argument that doesn't satisfy the signature, a functor whose result doesn't, and an unknown module.
"""
import harness

PROJECT = None
MODULES = ['monoid.c', 'sum.c', 'maxi.c', 'vec.c', 'fold.c', 'scan.c', 'pairs.c']
# app_run, by hand, for xs = {3, 1, 4, 1, 5}: the sum 14, the max 5, the pair fold (14, 5), the scan's
# length 5 and its last prefix 14, and the sum of the squares of the prefixes 3, 4, 8, 9, 14: 366
EXPECT = '14 5 14 5 5 14 366'
BAD = {
    'shape_mismatch.c': ("'Strs_append' does not match Monoid", []),
    'missing.c': ("Half does not define 'Half_append'", []),
    'arg_fail.c': ("Half does not define 'Half_append'", ['half_plain.c']),
    'result_fail.c': ("Broken does not define", []),
    'ghost.c': ("no module 'Ghost' to apply Fold to", []),
}


def run(p):
    orders = [MODULES + ['app.c', 'run.c'], ['run.c', 'app.c'] + list(reversed(MODULES))]
    for layout, conf in [('default', 'out=mod.h\n'), ('fragments', 'out=mod.h\nfragments=on\n')]:
        p.write('automod.conf', conf)
        for f in MODULES + ['app.c', 'run.c']:
            p.write(f, harness.case('compose', f).read_text())
        for order in orders:
            p.hub(*order)
            for f in ['app.c', 'run.c', 'sum.c', 'maxi.c']:
                p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
            p.link('demo', ['app.o', 'run.o', 'sum.o', 'maxi.o'])
            got = p.output('demo')
            p.check(got == EXPECT, f'{layout} in the order {" ".join(order)}: the program should print '
                    f'"{EXPECT}", got "{got}"')
            p.note(f'{layout} in the order {" ".join(order[:3])} ...: {EXPECT}')

    p.write('automod.conf', 'out=mod.h\n')
    for bad, (msg, extra) in sorted(BAD.items()):
        p.write('bad.c', harness.case('compose', 'bad', bad).read_text())
        for f in extra:
            p.write(f, harness.case('compose', 'bad', f).read_text())
        p.hub(*MODULES, *extra, 'bad.c', ok=False, msg=msg)
        p.note(f'{bad}: refused, {msg!r}')
