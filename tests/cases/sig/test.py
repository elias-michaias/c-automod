"""Signatures. `#define signature Ordered` declares one; `#define module IntOrd: Ordered` asserts
it, and automod checks that the module defines what the signature declares. A signature is
found by name, and importing one is an error."""
import harness

PROJECT = None


def run(p):
    p.write('automod.conf', 'out=mod.h\n')
    for f in ['ordered.c', 'intord.c', 'app.c', 'main.c']:
        p.write(f, harness.case('sig', f).read_text())
    p.hub('ordered.c', 'intord.c', 'app.c', 'main.c')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-fsyntax-only', 'ordered.c')
    for f in ['app.c', 'main.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'intord.c', '-o', 'intord.o')
    p.link('demo', ['app.o', 'main.o', 'intord.o'])
    p.check(p.output('demo') == '-1', 'the signature program should print -1')

    for bad in sorted(harness.case('sig', 'bad').glob('*.c')):
        p.write('bad.c', bad.read_text())
        p.hub('ordered.c', 'bad.c', ok=False)
    for f in ['sized.c', 'box.c', 'use.c']:
        p.write(f, harness.case('sig', f).read_text())
    p.hub('sized.c', 'box.c', 'use.c')
