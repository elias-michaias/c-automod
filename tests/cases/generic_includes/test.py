"""generic_includes: a file's own #include lines (at its top, before its first declaration or macro) are its dependencies,
outside the module system. The header reads each one once per translation unit, wherever the module or one of its
generic instances is visible, and an instance doesn't copy them. inc.h has no include guard, so a second read of it
would define inc_t twice, which strict C99 refuses: the program builds under -std=c99 -pedantic -Werror, with the
generics' instances, the module's ordinary code, and an importer all reading it, under every combination of templates
and unity. <stddef.h> is read by the type analyzer under the build's -std, not the compiler's default (C23's
nullptr_t)."""
import itertools
import json
import os
import re
import shutil

import harness

PROJECT = None
FLAGS = ['-std=c99', '-pedantic', '-Wall', '-Wextra', '-Werror', '-I.']

INC = '#define INC_ONE 1\ntypedef int inc_t;\n'
LIB = '''#define module lib
#include "mod.h"
#include <stddef.h>
#include <string.h>
#include "inc.h"

// -- private
typedef int T;

struct pair(T) { T a, b; inc_t tag; };

T pair_sum(T)(const pair(T) *p) { return p->a + p->b + (T)p->tag; }

size_t width(T)(void) { return sizeof(T) + INC_ONE - 1; }

size_t lib_len(const char *s) { return strlen(s); }

inc_t lib_check(void) {
    pair(int) p = {1, 2, 0};
    return (inc_t)(pair_sum(int)(&p) + (int)width(char)());
}
'''
APP = '''#define module app
#define import (lib)
#include "mod.h"
#include <stdio.h>

int main(void) {
    pair(int) a = {1, 2, 3};
    pair(long) b = {4, 5, 6};
    inc_t t = INC_ONE;
    printf("%d %ld %lu %lu %lu %d %d\\n", pair_sum(int)(&a), pair_sum(long)(&b), (unsigned long)width(int)(),
           (unsigned long)width(double)(), (unsigned long)lib_len("abc"), (int)lib_check(), (int)t);
    return 0;
}
'''
EXPECT = '6 15 4 8 3 4 1'


def build(p):
    for f in os.listdir(p.dir):
        if f.endswith('.o'):
            os.remove(p.path(f))
    objects = json.loads(p.read('.automod/automod.json'))['objects']
    built = []
    for i, o in enumerate(objects):
        src = os.path.relpath(os.path.normpath(os.path.join(str(p.dir), '.automod', o['source'])), str(p.dir))
        p.cc(*FLAGS, '-c', src, '-o', f'obj{i}.o')
        built.append(f'obj{i}.o')
    p.link('demo', built)
    return p.output('demo')


def run(p):
    p.write('inc.h', INC)
    p.write('lib.c', LIB)
    p.write('app.c', APP)
    for templates, unity in itertools.product(['inline', 'source'], ['off', 'on']):
        name = f'templates={templates} unity={unity}'
        shutil.rmtree(p.path('.automod'), ignore_errors=True)
        p.write('automod.conf', f'out=mod.h\nbuild=json\nviews=off\ntemplates={templates}\nunity={unity}\n')
        p.hub('lib.c', 'app.c')
        header = p.read('mod.h')
        lines = header.split('\n')
        for i, line in enumerate(lines):
            if re.match(r'#\s*include\s*["<](inc\.h|stddef\.h|string\.h|stdlib\.h)', line):
                p.check(i >= 2 and lines[i - 1].startswith('#define CMOD_INC_'),
                        f'{name}: each of the file\'s own includes is read once, under its guard: {line}')
        if templates == 'inline':
            code = header[header.index('/* ===== module pair_int code'):]
            code = code[:code.index('#endif\n#endif\n')]
            p.check('#include' not in code, f'{name}: an instance\'s code copies none of its file\'s includes')
        got = build(p)
        p.check(got == EXPECT, f'{name}: the program should print {EXPECT!r}, got {got!r}')
        p.note(f'{name}: inc.h read once per translation unit; prints {got}')
