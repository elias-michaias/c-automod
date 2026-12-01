"""A functor with two module arguments: #define template Table, (K: Ordered, V: Showable). The
program applies it twice, to IntOrd and Name and to IntOrd and Label, exports both
specializations from store.c, and main.c uses them without importing either argument. Each
argument is signature-checked, each instance is monomorphized from its own arguments, and a
file can export an instance it applies itself. The negative cases are the ways to get it
wrong, each refused with its message."""
import harness

MODULES = ['ordered.c', 'showable.c', 'intord.c', 'name.c', 'label.c', 'table.c', 'store.c']
OBJECTS = ['intord', 'name', 'label', 'store', 'main']

OK_PICK = ('#define module pick\n#define import (Table)\n#include "mod.h"\n'
           '#define Pick Table(IntOrd, Name)\n'
           'int pick_f(void) {\n  Pick_t t = 0;\n  return Pick_put(&t, 1, "a");\n}\n')


def bad(body):
    return '#define module bad\n' + body


def run(p):
    p.hub(*MODULES, 'main.c')
    for f in OBJECTS:
        p.cc('-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-c', f + '.c', '-o', f + '.o')
    p.link('app', [f + '.o' for f in OBJECTS])
    p.check(p.output('app') == 'one two\n#40 #90\none two three',
            'the program should print the two specializations and the store\'s own')

    # each instance uses its own arguments: Names shows names, Labels shows labels
    text = p.read('mod.h')
    p.check(text.count('len += Name_show(&p->val') == 1, 'Names should call Name_show once')
    p.check(text.count('len += Label_show(&p->val') == 1, 'Labels should call Label_show once')
    p.check(text.count('IntOrd_compare(&(*p)->key') >= 2, 'both should compare with IntOrd_compare')

    # the instances are named above the export and the include, so the export names what exists
    store = p.read('store.c')
    p.check(store.index('#define Names') < store.index('#define export'),
            'the instances should be named above the export')
    p.check(store.index('#define export') < store.index('#include'),
            'the export should be above the include')

    # the export names the instances, and app sees them through store alone
    p.write('pick.c', OK_PICK)
    p.hub(*MODULES, 'pick.c')
    p.cc('-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-c', 'pick.c', '-o', 'pick.o')

    base = MODULES
    cases = [
        ('arity', bad('#define import (Table, IntOrd)\n#include "mod.h"\n#define X Table(IntOrd)\n'),
         "'Table' takes 2 argument(s), not 1"),
        ('argument lacks the signature',
         bad('#define import (Table, IntOrd)\n#include "mod.h"\n#define X Table(IntOrd, IntOrd)\n'),
         'IntOrd does not define \'IntOrd_show\' (required by Showable)'),
        ('swapped arguments',
         bad('#define import (Table, IntOrd, Name)\n#include "mod.h"\n#define X Table(Name, IntOrd)\n'),
         "Name does not define 'Name_compare' (required by Ordered)"),
        ('ghost argument',
         bad('#define import (Table, IntOrd)\n#include "mod.h"\n#define X Table(IntOrd, Ghost)\n'),
         "no module 'Ghost' to apply Table to"),
        ('functor not imported',
         bad('#include "mod.h"\n#define X Table(IntOrd, Name)\n'),
         "calls Table(IntOrd, Name) but doesn't import it"),
        ('export of an instance another file applies',
         bad('#define import (store)\n#define export (Names)\n#include "mod.h"\n'),
         'export of Names needs #define import (Names)'),
        ('export of an unknown name',
         bad('#define import (store)\n#define export (Ghost)\n#include "mod.h"\n'),
         'export of Ghost needs #define import (Ghost)'),
    ]
    for label, src, msg in cases:
        p.write('bad.c', src)
        p.hub(*base, 'bad.c', ok=False, msg=msg)
        p.note(f'refused: {label}')

    # a signature assertion checks the module's functions against the signature
    p.write('badshow.c', '#define module BadShow: Showable\ntypedef int BadShow_t;\n'
                         'int BadShow_show(int *x, char *buf, int n) { return 0; }\n')
    p.hub('ordered.c', 'showable.c', 'badshow.c', ok=False,
          msg="'BadShow_show' does not match Showable")
    p.note('refused: a function that does not match its signature')
