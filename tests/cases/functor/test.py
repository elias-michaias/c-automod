"""Functors: #define template Set, (O: Ordered): SetS takes a module that satisfies Ordered.
#define IntSet Set(IntOrd) names the instance IntSet, so its symbols are IntSet_insert and so on,
with O_ replaced by IntOrd_. The argument is checked at the call, and the functor's own result
signature is checked on its body."""
import harness

PROJECT = None


def run(p):
    p.write('automod.conf', 'out=mod.h\n')
    for f in ['ordered.c', 'setS.c', 'intord.c', 'set.c', 'other.c', 'app.c', 'main.c']:
        p.write(f, harness.case('functor', f).read_text())
    p.hub('ordered.c', 'setS.c', 'intord.c', 'set.c', 'app.c', 'main.c')
    for f in ['app.c', 'main.c', 'intord.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'main.o', 'intord.o'])
    p.check(p.output('demo') == '2 1', 'the functor program should print "2 1"')

    for bad in sorted(harness.case('functor', 'bad').glob('*.c')):
        p.write('bad.c', bad.read_text())
        p.hub('ordered.c', 'setS.c', 'intord.c', 'set.c', 'other.c', 'bad.c', ok=False)
