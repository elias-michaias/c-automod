"""automod.conf in the current directory sets typedefs and out; command-line options win."""
import shutil

import harness

PROJECT = None


def run(p):
    shutil.copy(harness.REPO / 'example/c11/counter.c', p.path('counter.c'))
    p.write('automod.conf', 'out=gen/mod.h\ntypedefs=forbid\n')
    p.hub('counter.c', ok=False)
    p.hub('--typedefs=c11', 'counter.c')
    p.check(p.path('gen/mod.h').exists(), 'the command line should write gen/mod.h, from out= in automod.conf')
