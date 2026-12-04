"""generic_names: a template's function is named by its own name, and an instance adds the arguments after it: vec_push
is vec_push_int for int. A function needn't start with the template's name, so vec_of(T), which returns a vec(T), is
vec_of_int. The program prints the same as its calls say."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']

VEC = '''#define module vec
#include "mod.h"
// -- private
typedef int T;
struct vec(T) { T items[8]; int len; };
int vec_push(T)(vec(T) *v, T x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }
struct vec(T) vec_of(T)(T x) { vec(T) v = {{x}, 1}; return v; }
'''
APP = '''#define module app
#define import (vec)
#include "mod.h"
int app_run(void) { vec(int) v = vec_of(int)(3); vec_push(int)(&v, 4); return v.len + v.items[0]; }
'''
MAIN = '''#define module main
#define import (app)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\\n", app_run()); return 0; }
'''


def run(p):
    p.write('vec.c', VEC)
    p.write('app.c', APP)
    p.write('main.c', MAIN)
    p.write('automod.conf', 'out=mod.h\nviews=off\n')
    p.hub('vec.c', 'app.c', 'main.c')
    header = p.header()
    p.check('vec_of_int' in header, 'the instance should be vec_of_int')
    p.check('vec_push_int' in header, 'the instance should be vec_push_int')
    p.check('vec_int_of' not in header and 'vec_int_push' not in header,
            'a function should not take the type name before its own')
    p.note('generic_names: functions take their arguments after their name ok')
    for f in ['app.c', 'main.c']:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
    p.cc(*FLAGS, '-c', '.automod/units/vec.c', '-o', 'vec.o') if p.path('.automod/units/vec.c').exists() \
        else p.cc(*FLAGS, '-c', 'vec.c', '-o', 'vec.o')
    p.link('demo', ['vec.o', 'app.o', 'main.o'])
    p.check(p.output('demo') == '5', f'the program should print 5, printed {p.output("demo")!r}')
    p.note('generic_names: the program prints 5 ok')
