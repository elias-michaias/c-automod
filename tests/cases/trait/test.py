"""Static trait dispatch across translation units. The template's impl is written with c-trait's
def and registered in the instance, which is in the header, so a call in another file dispatches
to it. Needs c-trait's trait.h: set C_TRAIT_H to its path."""
import harness


def run(p):
    harness.c_trait(p)
    p.hub('vec.c', 'app.c', 'main.c')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'main.c', '-o', 'main.o')
    p.link('demo', ['main.o', 'app.o'])
    p.check(p.output('demo') == '3', 'the trait program should print 3')
