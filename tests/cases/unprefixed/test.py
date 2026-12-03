"""unprefixed: a module can write its own names without its prefix. With #define unprefixed in its files, push is vec_push
for everything that imports vec, and helper is renamed in every file of the module. The build compiles a copy of each file,
in which each name the module declares is renamed <module>_<name>. The source keeps its names, and the copy keeps its
lines, so an error points at the source line. Templates work the same way. A name used as a member, or a file that
already uses the prefixed form, is refused."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']

VEC = '''#define module vec
#define unprefixed
#include "mod.h"
struct t { int items[8]; int len; };
int push(struct t *v, int x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }
int helper(int x) { return x + 1; }
'''
VEC_MORE = '''#define module vec
#include "mod.h"
int twice(int x) { return helper(helper(x)); }
'''
APP = '''#define module app
#define import (vec)
#include "mod.h"
int app_run(void) { vec_t a = {{0}, 0}; vec_push(&a, 1); return vec_twice(3) + vec_helper(0); }
'''
MAIN = '''#define module main
#define import (app)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\\n", app_run()); return 0; }
'''
TVEC = '''#define module vec
#define unprefixed
#include "mod.h"
struct vec_t(t) { t items[8]; int len; };
int vec_t_push(t)(struct vec_t(t) *v, t x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }
'''
TAPP = '''#define module app
#define import (vec)
#include "mod.h"
int app_run(void) { vec_t(int) a = {{0}, 0}; vec_t_push_int(&a, 1); vec_t_push_int(&a, 2); return a.len; }
'''


def project(name, files):
    r = harness.Project(None, name)
    for rel, text in files.items():
        r.write(rel, text)
    r.write('automod.conf', 'out=mod.h\nviews=off\n')
    return r


def run(p):
    p.write('vec.c', VEC)
    p.write('vec_more.c', VEC_MORE)
    p.write('app.c', APP)
    p.write('main.c', MAIN)
    p.write('automod.conf', 'out=mod.h\nviews=off\n')
    p.hub('vec.c', 'vec_more.c', 'app.c', 'main.c')

    unit = p.read('.automod/units/vec.c')
    p.check('int vec_push(struct vec_t *v' in unit, 'the unit should compile the renamed push')
    p.check('int push(' not in unit, 'the unit should not have the unprefixed name')
    p.check('int vec_helper(' in unit, 'helper should be renamed too')
    p.check('int vec_helper(int x);' in p.header() and 'int vec_push(struct vec_t *v, int x);' in p.header(),
            'the header should declare the prefixed names')
    p.check('int push(' not in p.header(), 'the header should not declare the unprefixed name')
    p.check('int push(' in p.read('vec.c'), 'the source should keep its names')
    p.check('#define unprefixed' not in unit, 'the copy should not keep the marker')
    p.note('unprefixed: the unit renames push and helper, the header declares vec_ names ok')

    for src in ['.automod/units/vec.c', '.automod/units/vec_more.c', 'app.c', 'main.c']:
        obj = src.replace('.automod/units/', '').replace('/', '_')[:-2] + '.o'
        p.cc(*FLAGS, '-c', src, '-o', obj)
    p.link('demo', ['vec.o', 'vec_more.o', 'app.o', 'main.o'])
    p.check(p.output('demo') == '6', f'the program should print 6, printed {p.output("demo")!r}')
    p.note('unprefixed: the program prints 6 ok')

    p.write('bad.c', '#define module bad\n#define import (vec)\n#include "mod.h"\nint f(struct vec *v) { return push(v, 1); }\n')
    p.cc(*FLAGS, '-c', 'bad.c', '-o', 'bad.o', ok=False, msg='push')
    p.note('unprefixed: an importer cannot use the unprefixed name ok')

    # the copy keeps the lines: an error in the source points at its own line
    r = project('unp-lines', {
        'vec.c': '#define module vec\n#define unprefixed\n#include "mod.h"\nstruct t { int len; };\n'
                 'int push(struct t *v, int x) { return nothing_here; }\n',
    })
    r.hub('vec.c')
    r.cc(*FLAGS, '-c', '.automod/units/vec.c', '-o', 'vec.o', ok=False, msg='vec.c:5')
    r.note('unprefixed: an error points at the source line ok')

    # the same for a template: its names are renamed per instance, and the module's unit is its copy
    t = project('unp-tmpl', {'vec.c': TVEC, 'app.c': TAPP, 'main.c': MAIN})
    t.hub('vec.c', 'app.c', 'main.c')
    t.cc(*FLAGS, '-c', 'app.c', '-o', 'app.o')
    t.cc(*FLAGS, '-c', 'main.c', '-o', 'main.o')
    t.check('vec_t_push_int' in t.header(), 'the template instance should use its own name')
    t.note('unprefixed: a template renames its members ok')

    # the module's own name is refused as a declared name: its type is t
    r = project('unp-ownname', {
        'vec.c': '#define module vec\n#define unprefixed\n#include "mod.h"\nstruct vec { int len; };\n'
                 'int push(struct vec *v) { return v->len; }\n',
    })
    r.hub('vec.c', ok=False, msg="name the main type t")
    r.note('unprefixed: the module\'s own name is refused, the main type is t ok')

    # a name used as a member can't be renamed: the member access would break
    r = project('unp-member', {
        'vec.c': '#define module vec\n#define unprefixed\n#include "mod.h"\nstruct s { int push; };\n'
                 'int push(int x) { return x; }\nint get(struct s *p) { return p->push; }\n',
    })
    r.hub('vec.c', ok=False, msg='also a member name')
    r.note('unprefixed: a member with the same name is refused ok')

    # a file that already uses the prefixed form for something else would clash with the rename
    r = project('unp-clash', {
        'vec.c': '#define module vec\n#define unprefixed\n#include "mod.h"\nint vec_push(int x) { return x; }\n'
                 'int push(int x) { return vec_push(x); }\n',
    })
    r.hub('vec.c', ok=False, msg='prefixed form')
    r.note('unprefixed: a clash with the prefixed form is refused ok')
