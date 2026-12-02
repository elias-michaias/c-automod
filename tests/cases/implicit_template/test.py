"""Templates without #define template. A parameterized struct, union, or enum named as its module declares
the template, and so does a typedef of a type that uses its parameters, typedef const T *CPtr(T);. The
typedef of a template's own struct, typedef struct pair(T) {...} pair(T);, is the struct's typedef, written out.
The parameters come from the declaration. app prints values worked out by hand. A head named as another module
is refused, and that refusal is in bad/, a project of its own."""
import harness

PROJECT = None
MODULES = ['option.c', 'cptr.c', 'pair.c', 'app.c']
INSTANCES = ['option_int', 'CPtr_int', 'pair_int', 'pair_int_sum']
# o.some is 21, *p is the same 21, and pair_sum of {3, 4} is 7
EXPECT = '21 21 7'


def run(p):
    for f in MODULES:
        p.write(f, harness.case('implicit_template', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub(*MODULES)
    header = p.read('mod.h')
    for name in INSTANCES:
        p.check(name in header, f'the header should have {name}')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.link('demo', ['app.o'])
    p.check(p.output('demo').strip() == EXPECT, f'the program should print {EXPECT!r}')
    r = harness.Project(harness.case('implicit_template', 'bad'), 'implicit-refused')
    r.hub('refused.c', ok=False, msg='a template is named as its module')
    p.note('a parameterized head named as another module is refused')
