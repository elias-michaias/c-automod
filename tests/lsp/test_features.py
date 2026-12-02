"""`automod lsp` over the signature, functor, dispatch, and fileid fixtures: each name answers
go-to-definition with its source line, and an unsaved edit to a functor's template reaches the
header and the definition."""
import shutil

import harness
from client import Server, check_definition, header_text

PROJECT = None


def scratch(src, files, conf):
    """A project of the listed files from src, with conf as its automod.conf."""
    p = harness.Project(None, 'lsp-features')
    for f in files:
        shutil.copy(src / f, p.path(f))
    p.write('automod.conf', conf)
    return p


def run(p):
    functor = scratch(harness.case('functor'),
                      ['ordered.c', 'setS.c', 'intord.c', 'set.c', 'other.c', 'app.c', 'main.c'], 'out=mod.h\n')
    s = Server(functor.dir)
    app = functor.read('app.c')
    check_definition('functor instance (IntSet_insert)',
                     s.definition('app.c', 'IntSet_insert(&s, 3)', 'IntSet_insert'), 'set.c', 'int Set_insert(')
    check_definition('functor instance type (IntSet_t)',
                     s.definition('app.c', 'IntSet_t s', 'IntSet_t'), 'set.c', 'typedef struct Set_node *Set_t;')
    check_definition('functor alias (IntSet)', s.definition('app.c', '#define IntSet', 'IntSet'),
                     'app.c', '#define IntSet Set(IntOrd)')
    check_definition('module from another file (app_run)',
                     s.definition('main.c', 'app_run()', 'app_run'), 'app.c', 'int app_run(void) {')

    # an unsaved edit to the functor's template: the new instance function reaches the header, and its
    # definition is the unsaved line
    set_c = functor.read('set.c') + '\nint Set_extra(const Set_t *s) { return Set_size(s) * 10; }\n'
    app_new = app.replace('return IntSet_size(&s);', 'return IntSet_extra(&s);')
    s.change('set.c', set_c, 2)
    s.change('app.c', app_new, 2)
    p.check('IntSet_extra' in header_text(functor.path('mod.h')), 'the unsaved functor edit should reach the header')
    check_definition('unsaved functor edit (IntSet_extra)',
                     s.definition('app.c', 'return IntSet_extra', 'IntSet_extra', text=app_new),
                     'set.c', 'int Set_extra(', texts={'set.c': set_c})
    s.close()

    # signatures: a module that satisfies a signature answers for the names it defines
    sig = scratch(harness.case('sig'), ['intord.c', 'ordered.c', 'sized.c', 'box.c', 'use.c', 'app.c', 'main.c'],
                  'out=mod.h\n')
    s = Server(sig.dir)
    app = sig.read('app.c')
    check_definition('signature-satisfying function (IntOrd_compare)',
                     s.definition('app.c', 'IntOrd_compare(&a', 'IntOrd_compare'), 'intord.c', 'int IntOrd_compare(')
    check_definition('signature-satisfying type (IntOrd_t)',
                     s.definition('app.c', 'IntOrd_t a', 'IntOrd_t'), 'intord.c', 'typedef int IntOrd_t;')
    s.close()

    # a dispatch symbol answers with the template's function, and so does an explicit call
    disp = scratch(harness.case('dispatch'), ['vec.c', 'types.h', 'app.c', 'run.c'],
                   'out=mod.h\ndispatch=builtin\n')
    s = Server(disp.dir)
    check_definition('dispatch symbol (vec_push_, int)',
                     s.definition('app.c', 'n += vec_push_(&a, 1)', 'vec_push_'), 'vec.c', 'int vec_push(')
    check_definition('dispatch symbol (vec_push_, double)',
                     s.definition('app.c', 'n += vec_push_(&b, 1.5)', 'vec_push_'), 'vec.c', 'int vec_push(')
    check_definition('explicit call (vec_scale)',
                     s.definition('app.c', 'vec_scale(int, float)(2', 'vec_scale'), 'vec.c', 'int vec_scale(')
    s.close()

    # fileid: a struct defined in one file answers from that file
    c99 = scratch(harness.case('c99'),
                  ['vec.c', 'geom_seg.c', 'geom_pt.c', 'math_a.c', 'math_b.c', 'counter.c', 'stats.c', 'mac.c',
                   'app.c', 'main.c'], 'out=mod.h\n')
    s = Server(c99.dir)
    check_definition('fileid type (Pt)', s.definition('app.c', 'Pt p = pt_from_vec', 'Pt'),
                     'geom_pt.c', 'struct Pt {')
    s.close()
