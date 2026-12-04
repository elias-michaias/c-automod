"""unprefixed_sig: a signature and a functor's own names need no prefix, and no marker. The signature's t and compare are
IntOrd_t and IntOrd_compare when IntOrd asserts it; the functor's insert and size are IntSet_insert and IntSet_size when
Set(IntOrd) is applied. A file's own name is refused as a declared name, as for a module."""
import re

import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']

ORDERED = '''#define signature Ordered
#include "mod.h"
typedef struct t t;
int compare(const t *a, const t *b);
'''
INTORD = '''#define module IntOrd: Ordered
typedef int IntOrd_t;
int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x < *y ? -1 : *x > *y; }
'''
SET = '''#define module Set, (O: Ordered)
#include "mod.h"
#include <stdlib.h>

struct node { struct node *next; O_t key; };
typedef struct node *t;
typedef O_t elem;

int insert(t *s, elem x) {
    t *p = s;
    while (*p && O_compare(&(*p)->key, &x) < 0)
        p = &(*p)->next;
    if (*p && O_compare(&(*p)->key, &x) == 0)
        return 0;
    {
        t n = malloc(sizeof *n);
        if (!n)
            return 0;
        n->key = x;
        n->next = *p;
        *p = n;
    }
    return 1;
}

int size(const t *s) {
    int n = 0;
    for (t p = *s; p; p = p->next)
        n++;
    return n;
}
'''
APP = '''#define module app
#define import (Set, IntOrd)
#define IntSet Set(IntOrd)
#include "mod.h"

int app_count(void) {
    IntSet_t s = 0;
    IntSet_insert(&s, 3);
    IntSet_insert(&s, 1);
    IntSet_insert(&s, 3);
    return IntSet_size(&s);
}
'''
MAIN = '''#define module main
#define import (app)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\\n", app_count()); return 0; }
'''


def project(name, files):
    r = harness.Project(None, name)
    for rel, text in files.items():
        r.write(rel, text)
    r.write('automod.conf', 'out=mod.h\nviews=off\n')
    return r


def run(p):
    p.write('ordered.c', ORDERED)
    p.write('intord.c', INTORD)
    p.write('set.c', SET)
    p.write('app.c', APP)
    p.write('main.c', MAIN)
    p.write('automod.conf', 'out=mod.h\nviews=off\n')
    p.hub('ordered.c', 'intord.c', 'set.c', 'app.c', 'main.c')

    header = p.header()
    p.check('IntSet_insert' in header and 'IntSet_size' in header, 'the instance should have the applied prefix')
    p.check(not re.search(r'\b(Set_insert|insert)\b', header), 'the functor should not keep its unprefixed names')
    p.check('IntOrd_compare' in header, 'the assertion should map the signature to the module')
    p.note('unprefixed_sig: the names are prefixed on use ok')

    p.cc(*FLAGS, '-fsyntax-only', 'ordered.c', ok=True)
    p.note('unprefixed_sig: the signature file is C on its own ok')

    for f in ['intord.c', 'app.c', 'main.c']:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['intord.o', 'app.o', 'main.o'])
    p.check(p.output('demo') == '2', f'the program should print 2, printed {p.output("demo")!r}')
    p.note('unprefixed_sig: the program prints 2 ok')

    # a signature's own name is refused, as a module's is: its main type is t
    r = project('sig-ownname', {'ordered.c': '#define signature Ordered\n#include "mod.h"\n'
                                             'typedef struct Ordered Ordered;\n'})
    r.hub('ordered.c', ok=False, msg="the signature's own name")
    r.note('unprefixed_sig: a signature named by its own name is refused ok')

    # a functor's own name is refused too
    r = project('set-ownname', {'set.c': '#define module Set, (O: Ordered)\n#include "mod.h"\n'
                                         'struct Set { int n; };\nint insert(struct Set *s) { return 0; }\n',
                                'ordered.c': ORDERED})
    r.hub('ordered.c', 'set.c', ok=False, msg="the module's own name")
    r.note('unprefixed_sig: a functor named by its own name is refused ok')
