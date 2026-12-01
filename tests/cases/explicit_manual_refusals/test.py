"""explicit_manual_refusals: a function with its own type argument is refused with dispatch when no
parameter has the template's type to choose its instance by. Without dispatch it is not refused: its
copies are called by name."""
import harness

TPL = ('#define template option, (T: type)\n#include "mod.h"\n#define T int\n'
       'struct option(T) { int has; T value; };\n'
       'int option_size(option(T) *x, int (*f)(int)) { return x->has; }\n'
       'int option_twice(int y, int (*f)(int)) { return y; }\n'
       'int option_count(void) { return 0; }\n')


def run(p):
    p.write('option.c', '#define template option, (T: type)\n#include "mod.h"\n#define T int\n'
            'struct option(T) { int has; T value; };\n'
            'option(U) option_map(U)(const option(T) *src, U (*f)(T)) { option(U) o = {0, 0}; return o; }\n')
    p.write('app.c', '#define module app\n#define import (option)\n#include "mod.h"\n'
            'int app_run(void) { option(int) a = {1, 1}; return option_map(int)(&a, 0).has; }\n')
    p.write('automod.conf', 'out=mod.h\n')
    p.hub('option.c', 'app.c')
    p.write('automod.conf', 'out=mod.h\ndispatch=builtin\n')
    p.write('option.c', '#define template option, (T: type)\n#include "mod.h"\n#define T int\n'
            'struct option(T) { int has; T value; };\n'
            'option(U) option_map(U)(int n, U (*f)(int)) { option(U) o = {0, 0}; return o; }\n')
    p.hub('option.c', 'app.c', ok=False, msg="no parameter of the template's type")
