"""Submodules by name: geom_pt is the submodule pt of geom, an ordinary module that imports its parent
as any module does. Importing geom_pt doesn't bring geom's declarations, and importing geom doesn't
bring geom_pt. Each config builds the same program, and the cases where a file lacks an import are refused."""
import itertools

import harness

PROJECT = 'tests/cases/submodule'
FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c']


# written into the scratch project only: a project's hub fails on any of its files, so a file that's meant
# to fail mustn't sit in the folder the editor reads as a project
ONLY_PT_USES_PARENT = ('#define module only_pt_uses_parent\n#define import (geom_pt)\n#include "mod.h"\n'
                       'int only_pt_uses_parent_run(void) { struct point p = {1, 1}; return geom_len(p); }\n')
ONLY_GEOM = ('#define module only_geom\n#define import (geom)\n#include "mod.h"\n'
             'int only_geom_run(void) { return geom_pt_origin(); }\n')
OLD_STYLE = '#define module old_style\n#define import (geom::point)\n#include "mod.h"\n'


def run(p):
    for unity, fragments in itertools.product(['off', 'on'], ['off', 'on']):
        p.write('automod.conf', f'out=mod.h\nunity={unity}\nfragments={fragments}\n')
        for f in ['demo', 'mod.h']:
            if p.path(f).exists():
                p.path(f).unlink()
        p.hub('geom.c', 'geom_pt.c', 'app.c', 'only_pt.c', 'main.c')
        name = f'unity={unity} fragments={fragments}'
        for f in ['geom', 'geom_pt', 'app', 'only_pt', 'main']:
            p.cc(*FLAGS, f + '.c', '-o', f + '.o')
        p.link('demo', ['geom.o', 'geom_pt.o', 'app.o', 'only_pt.o', 'main.o'])
        p.check(p.output('demo') == '7', f'{name}: the program should print 7')
        p.note(f'submodule: {name} ok')
    p.write('automod.conf', 'out=mod.h\n')
    p.write('only_pt_uses_parent.c', ONLY_PT_USES_PARENT)
    p.write('only_geom.c', ONLY_GEOM)
    p.write('old_style.c', OLD_STYLE)
    p.hub('geom.c', 'geom_pt.c', 'only_pt_uses_parent.c', 'only_geom.c')
    p.cc(*FLAGS, 'only_pt_uses_parent.c', '-o', 'x.o', ok=False, msg='geom_len')
    p.cc(*FLAGS, 'only_geom.c', '-o', 'y.o', ok=False, msg='geom_pt_origin')
    p.note('submodule: an import is not inherited ok')
    p.hub('geom.c', 'old_style.c', ok=False, msg="import takes module names, as in #define import (vec, math)")
    p.note('submodule: a :: in an import is refused ok')
