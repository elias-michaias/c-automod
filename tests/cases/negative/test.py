"""Programs that must be rejected, and names that must not leak: a typedef of a struct body,
a function-pointer signature the header can't spell, --typedefs=forbid over a project that
needs a typedef, a module without its fileid, and a private name used from another file."""
import shutil

import harness

PROJECT = 'example/c99'
FILES = ['vec.c', 'geom_seg.c', 'geom_pt.c', 'math_a.c', 'math_b.c', 'counter.c', 'stats.c',
         'mac.c', 'app.c', 'main.c']


def run(p):
    for f in ['aggregate_typedef.c', 'fnptr_signature.c']:
        shutil.copy(harness.case('negative', f), p.path(f))
    p.hub('aggregate_typedef.c', ok=False)
    p.hub('fnptr_signature.c', ok=False)
    p.hub('--typedefs=forbid', *FILES, ok=False)

    # geom_pt.c without its fileid: geom_seg.c can't use Pt by value
    q = harness.Project(harness.REPO / 'example/c99', 'negative-fileid')
    q.write('geom_pt.c', ''.join(line for line in q.read('geom_pt.c').splitlines(True)
                                 if '#define fileid' not in line))
    q.hub(*FILES)
    q.cc('-std=c99', '-I.', '-c', 'geom_seg.c', '-o', 'geom_seg.o', ok=False)

    # a private name of app.c, used by app.c's own function, is not visible to other files
    r = harness.Project(harness.REPO / 'example/c99', 'negative-private')
    r.write('app.c', r.read('app.c') + 'int leaked(void) { return VEC2_SECRET; }\n')
    r.hub(*FILES)
    r.cc('-std=c99', '-I.', '-c', 'app.c', '-o', 'app.o', ok=False)
