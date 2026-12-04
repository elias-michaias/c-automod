"""Re-exports: #define export (a, b) passes a file's imports on to whoever imports the module. A
consumer sees exported modules and nothing else, exports pass on transitively, a template
exports its instances, and a bad export list is rejected."""
import harness

PROJECT = None

FILES = {
    'foo.c': '#define module foo\n#include "mod.h"\nint foo_f(void) { return 1; }\n',
    'baz.c': '#define module baz\n#include "mod.h"\nint baz_g(void) { return 2; }\n',
    'bar.c': '#define module bar\n#define import (foo, baz)\n#define export (foo)\n#include "mod.h"\n'
             'int bar_h(void) { return foo_f() + baz_g(); }\n',
    'app.c': '#define module app\n#define import (bar)\n#include "mod.h"\nint app_k(void) { return foo_f(); }\n',
    'mid.c': '#define module mid\n#define import (bar)\n#define export (bar)\n#include "mod.h"\n'
             'int mid_m(void) { return bar_h(); }\n',
    'top.c': '#define module top\n#define import (mid)\n#include "mod.h"\nint top_t(void) { return foo_f(); }\n',
}

HIDDEN = ('#define module hidden\n#define import (bar)\n#include "mod.h"\n'
          'int hidden_k(void) { return baz_g(); }\n')

LIB = ('#define module lib\n#define import (Set, IntOrd)\n#define export (Set)\n#include "mod.h"\n'
       '#define IntSet Set(IntOrd)\n'
       'int lib_run(void) {\n  IntSet_t s = 0;\n  IntSet_insert(&s, 3);\n  IntSet_insert(&s, 1);\n'
       '  IntSet_insert(&s, 3);\n  return IntSet_size(&s);\n}\n')

MAIN = ('#define module run\n#define import (lib)\n#include "mod.h"\n'
        'int run_main(void) {\n  IntSet_t s = 0;\n  IntSet_insert(&s, 5);\n'
        '  return lib_run() * 10 + IntSet_size(&s);\n}\n')

DEMO = '#include <stdio.h>\nint run_main(void);\nint main(void) { printf("%d\\n", run_main()); return 0; }\n'


def run(p):
    p.write('automod.conf', 'out=mod.h\n')
    for name, text in FILES.items():
        p.write(name, text)
    p.hub('foo.c', 'baz.c', 'bar.c', 'app.c', 'mid.c', 'top.c')
    for f in ['bar', 'app', 'mid', 'top']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-c', f + '.c', '-o', f + '.o')

    # baz is imported by bar but not exported, so hidden can't see it
    p.write('hidden.c', HIDDEN)
    p.hub('foo.c', 'baz.c', 'bar.c', 'hidden.c')
    p.cc('-std=gnu11', '-Werror=implicit-function-declaration', '-fsyntax-only', 'hidden.c', ok=False)

    # a template exported by a module: its instance is visible to the module's importers
    q = harness.Project(harness.case('functor'), 'export-functor')
    q.write('automod.conf', 'out=mod.h\n')
    q.write('lib.c', LIB)
    q.write('main.c', MAIN)
    q.hub('ordered.c', 'setS.c', 'intord.c', 'set.c', 'lib.c', 'main.c')
    for f in ['lib', 'main', 'intord']:
        q.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f + '.c', '-o', f + '.o')
    q.write('demo.c', DEMO)
    q.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-c', 'demo.c', '-o', 'demo.o')
    q.link('demo', ['lib.o', 'main.o', 'intord.o', 'demo.o'])
    q.check(q.output('demo') == '21', 'the template export program should print 21')

    # export lists are checked: a name must be imported, and a template can't export
    p.write('notimp.c', '#define module notimp\n#define import (foo)\n#define export (baz)\n#include "mod.h"\n')
    p.hub('foo.c', 'baz.c', 'notimp.c', ok=False)
    p.write('tmpl.c', '#define module tmpl\n#define export (foo)\n#include "mod.h"\n// -- private\n#define T int\nstruct tmpl(T) { T x; };\n')
    p.hub('foo.c', 'tmpl.c', ok=False)
