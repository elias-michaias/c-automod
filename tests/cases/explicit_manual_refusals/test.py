"""explicit_manual_refusals: a function with its own type argument names every type its head uses, the
owner's first: option_map(T, U) for a head that uses the owner T and the function's own U. A head that
uses T without naming it is refused. A head that uses no template type is a generic member, with no owner
to name, and is accepted as written."""
import harness

OPTION_H = ('#define module option\n#include "mod.h"\n// -- private\n#define T int\n'
            'struct option(T) { int has; T value; };\n')
APP = ('#define module app\n#define import (option)\n#include "mod.h"\n'
       'int app_run(void) { option(int) a = {1, 1}; return option_map(int, int)(&a, 0).has; }\n')


def run(p):
    p.write('automod.conf', 'out=mod.h\n')
    p.write('app.c', APP)
    p.write('option.c', OPTION_H +
            'option(U) option_map(T, U)(const option(T) *src, U (*f)(T)) { option(U) o = {0, 0}; return o; }\n')
    p.hub('option.c', 'app.c')
    p.write('option.c', OPTION_H +
            'option(U) option_map(U)(const option(T) *src, U (*f)(T)) { option(U) o = {0, 0}; return o; }\n')
    p.hub('option.c', 'app.c', ok=False,
          msg="'option_map' uses T in its head, but its type list doesn't name it")
    p.write('option.c', OPTION_H +
            'option(U) option_map(U, T)(const option(T) *src, U (*f)(T)) { option(U) o = {0, 0}; return o; }\n')
    p.hub('option.c', 'app.c', ok=False,
          msg="'option_map' names the template's parameters in its type list, all of them in order, before its own")
    p.write('option.c', OPTION_H +
            'option(U) option_make(U)(int n, U (*f)(int)) { option(U) o = {0, 0}; return o; }\n')
    p.write('app.c', '#define module app\n#define import (option)\n#include "mod.h"\n'
            'int app_run(void) { return 0; }\n')
    p.hub('option.c', 'app.c')
