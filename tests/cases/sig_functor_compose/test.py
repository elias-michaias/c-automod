"""Signatures with parametric types, and functors applied to modules that conform to them. store.c declares
Store, whose Store_cell(K, V) is a two-parameter struct. hashmap and assoc both assert Store: hashmap names its
parameters K and V, assoc names them Key and Val, and automod doesn't check parameter names, only the name and
kind of the template. Index(S: Store) uses S_cell(int, float), so each application of Index gets its own cell:
HashIdx_total() is 3, AssocIdx_total() is 3, and the program prints 33.

Each refusal is a project of its own: a module that asserts Store without its cell, a module whose cell is a union
where Store asks for a struct, and an application of Index to a module that doesn't define the cell."""
import harness

PROJECT = None
FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']
FILES = ['store.c', 'hashmap.c', 'assoc.c', 'index.c', 'app.c']


def run(p):
    for f in FILES:
        p.write(f, harness.case('sig_functor_compose', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub(*FILES)
    p.cc(*FLAGS, '-fsyntax-only', 'store.c')
    p.cc(*FLAGS, '-c', 'app.c', '-o', 'app.o')
    p.link('demo', ['app.o'])
    p.check(p.output('demo').strip() == '33', 'the program should print 33: 3 for each application of Index')

    r = harness.Project(None, 'sig-functor-noc')
    r.write('store.c', harness.case('sig_functor_compose', 'store.c').read_text())
    r.write('noc.c', harness.case('sig_functor_compose', 'bad', 'noc.c').read_text())
    r.hub('store.c', 'noc.c', ok=False, msg="noc does not define the template 'noc_cell' (required by Store)")

    k = harness.Project(None, 'sig-functor-kind')
    k.write('store.c', harness.case('sig_functor_compose', 'store.c').read_text())
    k.write('ucell.c', harness.case('sig_functor_compose', 'bad', 'ucell.c').read_text())
    k.hub('store.c', 'ucell.c', ok=False, msg='ucell_cell is a union, but Store asks for a struct')

    a = harness.Project(None, 'sig-functor-apply')
    a.write('store.c', harness.case('sig_functor_compose', 'store.c').read_text())
    a.write('index.c', harness.case('sig_functor_compose', 'index.c').read_text())
    a.write('plain.c', harness.case('sig_functor_compose', 'bad', 'plain.c').read_text())
    a.write('apply.c', harness.case('sig_functor_compose', 'bad', 'apply.c').read_text())
    a.hub('store.c', 'plain.c', 'index.c', 'apply.c', ok=False,
          msg="plain does not define the template 'plain_cell' (required by Store)")
    p.note('Index applied to a module without its cell is refused, and so is a union where a struct is asked for')
