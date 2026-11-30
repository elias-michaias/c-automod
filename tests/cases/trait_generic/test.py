"""A generic trait family implemented by a template. Into(T) is a template whose instances are the
traits Into_int, Into_float; vec(T) implements Into(T) for its own element type. The call to
Into(int) comes from a template body, and only.c sees vec(int) without importing Into, so the
trait's visibility follows the instance. Needs c-trait's trait.h: set C_TRAIT_H to its path."""
import harness


def run(p):
    harness.c_trait(p)
    p.hub('into.c', 'vec.c', 'app.c', 'only.c', 'main.c')
    for f in ['app.c', 'only.c', 'main.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'only.o', 'main.o'])
    p.check(p.output('demo') == '7 5', 'the generic trait program should print "7 5"')
