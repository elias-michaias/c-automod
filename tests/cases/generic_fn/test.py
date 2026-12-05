"""generic_fn: a generic function is an ordinary function with type parameters, NAME(T, ...)(params), and each set of
types a call names makes one copy of it, NAME_T_.... Its name is free: it needn't start with its module's name or a
type's, as max_of(T), first(A, B) and len_of(S) don't. Each function is a template of its own, with its own list, so a
module can hold any number of them, with any names and parameters, and a call makes only the function it names: no
call makes len_of(int), which wouldn't compile. A generic function can live in a plain module or beside a template's
type (ident(U) in vec), be static or private, call other generic functions with its parameters, use the module's
macros and types, and be declared before it's defined. The module's own files call them, in the file that defines
them and in its other files, as they call its other functions, and an ordinary function in a template's module uses
the template and the generic functions with concrete types and stays one function (vec_total).

The program checks the copies' types with _Static_assert (in app.c, and in num.c, the generic functions' own file),
which the monomorphized build keeps as the project wrote them, and prints values worked out by hand, under every
combination of unity, fragments and templates, and with dispatch symbols (max_of_(3, 4)). Each file also reads as C on
its own, as the editor reads it. The refusals: a generic function declared twice with different type parameters, one
named as a template of its module, a call without the import, and a call of another module's private one."""
import itertools
import json
import os
import shutil

import harness

PROJECT = None
FILES = ['seq.c', 'num.c', 'num_more.c', 'num_plain.c', 'vec.c', 'app.c']
FLAGS = ['-Wall', '-Wextra', '-Werror', '-I.']
EXPECT = '\n'.join([
    '4 2.5 10 10',      # max_of(int), max_of(double), num_clamp(int)(15, 0, 10), num_twice(5)
    'q 4.5 9 7',        # first(char, double), first(double, char), max3(int), max3(long)
    '3 10 35 16 5',     # len_of(seq), num_biggest 9 + 1, num_cubes 8 + 27, num_more_top 8 + 2 + 6, num_accum 2 + 3
    '7 2.5 11 0.25 101',  # first_or(int), first_or(double), ident(int), ident(double), plus_base(int)
    '6.5 12 15 9 42',   # sum3(float), quad(int)(3), num_plain_max 11 + 4, vec_total 1 + 5 + 2 + 1, twice(long)
])
# every copy the program makes, and the ones no call names, which must not be made
MADE = ['max_of_int', 'max_of_double', 'max_of_long', 'first_char_double', 'first_double_char', 'len_of_seq', 'sq_int',
        'sq_long', 'hidden_cube_int', 'accum_add_int', 'accum_add_double', 'twice_later_int', 'quad_long', 'sum3_float',
        'sum3_long', 'ident_int', 'ident_double', 'ident_long', 'first_or_int', 'vec_push_double', 'twice_long']
NOT_MADE = ['len_of_int', 'max_of_char', 'quad_double', 'num_int', 'vec_total_int', 'vec_long']

DISPATCH = '''#define module disp
#define import (num, vec)
#include "mod.h"

int disp_run(void) {
    vec(int) v = {{0}, 0};
    vec_push_(&v, 5);
    return max_of_(3, 4) + (int)max_of_(1.5, 0.5) + first_or_(&v, -1) + ident_(2) + first_(6, 2.5);
}
'''
DISPATCH_MAIN = '''#define module dmain
#define import (disp)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\\n", disp_run()); return 0; }
'''


def build(p, std, name):
    """Compiles each object the json build file lists, links them, and returns what the program prints."""
    for f in os.listdir(p.dir):
        if f.endswith('.o'):
            os.remove(p.path(f))
    objects = json.loads(p.read('.automod/automod.json'))
    srcs = [o['source'] for o in objects['objects']]
    built = []
    for i, s in enumerate(srcs):
        src = os.path.relpath(os.path.normpath(os.path.join(str(p.dir), '.automod', s)), str(p.dir))
        o = f'obj{i}.o'
        p.cc(std, *FLAGS, '-c', src, '-o', o)
        built.append(o)
    p.link('demo', built)
    return p.output('demo')


def fresh(p):
    shutil.rmtree(p.path('.automod'), ignore_errors=True)
    for f in ['mod.h', 'mod.h.symbols']:
        if p.path(f).exists():
            p.path(f).unlink()


def run(p):
    for f in FILES:
        p.write(f, harness.case('generic_fn', f).read_text())

    for unity, fragments, templates in itertools.product(['off', 'on'], ['off', 'on'], ['inline', 'source']):
        name = f'unity={unity} fragments={fragments} templates={templates}'
        fresh(p)
        p.write('automod.conf', f'out=mod.h\nbuild=json\nunity={unity}\nfragments={fragments}\ntemplates={templates}\n')
        p.hub(*FILES)
        if unity == 'off' and fragments == 'off':
            header = p.header()
            for c in MADE:
                p.check(c in header, f'{name}: the header should have the copy {c}')
            for c in NOT_MADE:
                p.check(c not in header, f'{name}: nothing calls for {c}, so it should not be made')
        got = build(p, '-std=c11', name)
        p.check(got == EXPECT, f'{name}: the program should print\n{EXPECT}\ngot\n{got}')
        p.note(f'{name}: prints what it should')

    # each file reads as C on its own, as the editor reads it: num.c's and vec.c's static assertions hold there too,
    # and in vec.c, vec(T) is the type the file defines while vec(int) and vec(double) are the instances
    fresh(p)
    p.write('automod.conf', 'out=mod.h\n')
    p.hub(*FILES)
    for f in FILES:
        p.cc('-std=c11', *FLAGS, '-fsyntax-only', f)
    p.note('each file reads as C on its own')

    # the dispatch symbols choose the copy from the arguments, as a template's do; first_(6, 2.5) makes
    # first(int, double), which the types pass reads from the arguments
    p.write('disp.c', DISPATCH)
    p.write('dmain.c', DISPATCH_MAIN)
    for mode, std in [('c11', '-std=c11'), ('builtin', '-std=gnu99')] if harness.TYPES_PASS else []:
        fresh(p)
        p.write('automod.conf', f'out=mod.h\nbuild=json\ndispatch={mode}\n')
        p.hub(*FILES[:-1], 'disp.c', 'dmain.c')
        p.check('max_of_' in p.header(), f'dispatch={mode}: max_of should have a dispatch symbol')
        # 4 + 1 + 5 + 2 + 6
        got = build(p, std, f'dispatch={mode}')
        p.check(got == '18', f'dispatch={mode}: the program should print 18, got {got!r}')
        p.note(f'dispatch={mode}: max_of_, first_, ident_ and first_or_ choose their copies')

    # the refusals
    q = harness.Project(None, 'generic_fn-refusals')
    q.write('automod.conf', 'out=mod.h\n')
    q.write('twice.c', '#define module twice\n#include "mod.h"\n// -- private\ntypedef int T;\n// -- private\n'
            'typedef int U;\nT pick(T)(T a);\nU pick(U)(U a) { return a; }\n')
    q.hub('twice.c', ok=False, msg='a generic function is declared twice with different type parameters')
    q.write('named.c', '#define module named\n#include "mod.h"\n// -- private\ntypedef int T;\n// -- private\n'
            'typedef int U;\nstruct box(T) { T v; };\nU box(U)(U a) { return a; }\n')
    q.hub('named.c', ok=False, msg="a generic function is named as one of the module's templates")
    q.write('lib.c', '#define module lib\n#include "mod.h"\n// -- private\ntypedef int T;\nT dup(T)(T a) { return a; }\n')
    q.write('user.c', '#define module user\n#include "mod.h"\nint user_f(void) { return dup(int)(1); }\n')
    q.hub('lib.c', 'user.c', ok=False, msg="calls dup(int) but doesn't import it: add #define import (lib)")
    q.write('hid.c', '#define module hid\n#include "mod.h"\n// -- private\ntypedef int T;\n// -- private\n'
            'T secret(T)(T a) { return a; }\nT open_dup(T)(T a) { return secret(T)(a); }\n')
    q.write('peek.c', '#define module peek\n#define import (hid)\n#include "mod.h"\n'
            'int peek_ok(void) { return open_dup(int)(1); }\nint peek_bad(void) { return secret(int)(1); }\n')
    q.hub('hid.c', 'peek.c', ok=False, msg='calls secret(int), which is private to hid')
    p.note('refusals: two lists for one function, a function named as a template, a call without its import, a call '
           'of another module\'s private generic function')

    # a struct named as its module, holding an enum of the module: the header orders the two by what they use, and
    # the file name in a #line directive ("acc.c") is no use of struct acc
    r = harness.Project(None, 'generic_fn-acc')
    r.write('automod.conf', 'out=mod.h\n')
    r.write('acc.c', '#define module acc\n#include "mod.h"\n// -- private\ntypedef int T;\n'
            'enum acc_kind { ACC_SUM, ACC_MAX };\nstruct acc { enum acc_kind kind; long total; };\n'
            'void acc_add(T)(struct acc *a, T x) { a->total += (long)x; }\n')
    r.write('use.c', '#define module use\n#define import (acc)\n#include "mod.h"\n'
            'long use_run(void) { acc a = {ACC_MAX, 1}; acc_add(int)(&a, 2); return a.total; }\n')
    r.hub('acc.c', 'use.c')
    r.cc('-std=c99', *FLAGS, '-c', 'use.c', '-o', 'use.o')
    p.note('struct acc in the module acc reaches its importers')

    # a template whose type holds an enum of its module by value, used with a concrete type by an ordinary function of
    # the module, in the template's file and in another file of the module: the header defines the module's types for
    # those units, ahead of the instance's, and the units leave their own out
    o = harness.Project(None, 'generic_fn-own-types')
    o.write('option.c', '#define module option\n#include "mod.h"\n// -- private\n#define T int\n\n'
            'enum option_tag { OPTION_SOME, OPTION_NONE };\nstruct option(T) { enum option_tag tag; T some; };\n\n'
            'struct option(T) option_some(T)(T v) { struct option(T) o; o.tag = OPTION_SOME; o.some = v; return o; }\n\n'
            'int option_check(void) { option(int) o = option_some(int)(3); return o.tag == OPTION_SOME ? o.some : -1; }\n')
    o.write('option_more.c', '#define module option\n#include "mod.h"\n'
            'struct option_pair { int n; };\n'
            'int option_more(void) { option(long) o = option_some(long)(4); struct option_pair p = {1}; '
            'return o.tag == OPTION_SOME ? (int)o.some + p.n : -1; }\n')
    o.write('main.c', '#define module main\n#define import (option)\n#include "mod.h"\n#include <stdio.h>\n'
            'int main(void) { option(int) o = option_some(int)(2); printf("%d %d %d\\n", option_check(), option_more(), '
            'o.some); return 0; }\n')
    for unity, templates in itertools.product(['off', 'on'], ['inline', 'source']):
        fresh(o)
        o.write('automod.conf', f'out=mod.h\nbuild=json\nunity={unity}\ntemplates={templates}\n')
        o.hub('option.c', 'option_more.c', 'main.c')
        got = build(o, '-std=c99', 'own types')
        o.check(got == '3 5 2', f'unity={unity} templates={templates}: the program should print 3 5 2, got {got!r}')
        # the editor reads option.c as written: option(int) is complete where option_check uses it, though the header
        # comes before the file's enum (the template's head defines it)
        o.cc('-std=c99', '-pedantic', *FLAGS, '-fsyntax-only', 'option.c')
    p.note('a module uses its template with a concrete type, though the template holds the module\'s enum')
    # with a fileid on the template's file, the module's other files read its types in the editor too
    o.write('option.c', o.read('option.c').replace('#define module option\n', '#define module option\n#define fileid option_c\n'))
    o.write('option_more.c', o.read('option_more.c').replace('struct option_pair { int n; };\n', ''))
    o.write('option_more.c', o.read('option_more.c').replace('struct option_pair p = {1}; ', '').replace('+ p.n', '+ 1'))
    fresh(o)
    o.write('automod.conf', 'out=mod.h\nbuild=json\n')
    o.hub('option.c', 'option_more.c', 'main.c')
    got = build(o, '-std=c99', 'own types, fileid')
    o.check(got == '3 5 2', f'fileid: the program should print 3 5 2, got {got!r}')
    for f in ['option.c', 'option_more.c', 'main.c']:
        o.cc('-std=c99', '-pedantic', *FLAGS, '-fsyntax-only', f)
    p.note('each file of the module reads as C in the editor, with option.c\'s fileid')
