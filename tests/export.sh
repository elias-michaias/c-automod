#!/bin/sh
# Re-exports: #define export (a, b) passes a file's imports on to whoever imports the module.
# A consumer sees exported modules and nothing else, exports pass on transitively, a
# template exports its instances, and a bad export list is rejected.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
printf 'out=mod.h\n' > automod.conf

cat > foo.c << 'EOF'
#define module foo
#include "mod.h"
int foo_f(void) { return 1; }
EOF
cat > baz.c << 'EOF'
#define module baz
#include "mod.h"
int baz_g(void) { return 2; }
EOF
cat > bar.c << 'EOF'
#define module bar
#define import (foo, baz)
#define export (foo)
#include "mod.h"
int bar_h(void) { return foo_f() + baz_g(); }
EOF
cat > app.c << 'EOF'
#define module app
#define import (bar)
#include "mod.h"
int app_k(void) { return foo_f(); }
EOF
cat > mid.c << 'EOF'
#define module mid
#define import (bar)
#define export (bar)
#include "mod.h"
int mid_m(void) { return bar_h(); }
EOF
cat > top.c << 'EOF'
#define module top
#define import (mid)
#include "mod.h"
int top_t(void) { return foo_f(); }
EOF
"$exe" hub foo.c baz.c bar.c app.c mid.c top.c
for f in bar app mid top; do
  cc -std=gnu11 -Wall -Wextra -Werror -c $f.c -o $f.o
done

# baz is imported by bar but not exported, so app can't see it
cat > hidden.c << 'EOF'
#define module hidden
#define import (bar)
#include "mod.h"
int hidden_k(void) { return baz_g(); }
EOF
"$exe" hub foo.c baz.c bar.c hidden.c
if cc -std=gnu11 -Werror=implicit-function-declaration -fsyntax-only hidden.c 2>/dev/null; then
  echo "export: a module that isn't exported should not be visible"
  exit 1
fi

# a template exported by a module: its instance is visible to the module's importers
mkdir functor
cp /home/elias/Projects/c-automod/tests/functor/ordered.c \
   /home/elias/Projects/c-automod/tests/functor/setS.c \
   /home/elias/Projects/c-automod/tests/functor/intord.c \
   /home/elias/Projects/c-automod/tests/functor/set.c functor/
cat > functor/lib.c << 'EOF'
#define module lib
#define import (Set, IntOrd)
#define export (Set)
#include "mod.h"
#define IntSet Set(IntOrd)
int lib_run(void) {
  IntSet_t s = 0;
  IntSet_insert(&s, 3);
  IntSet_insert(&s, 1);
  IntSet_insert(&s, 3);
  return IntSet_size(&s);
}
EOF
cat > functor/main.c << 'EOF'
#define module run
#define import (lib)
#include "mod.h"
int run_main(void) {
  IntSet_t s = 0;
  IntSet_insert(&s, 5);
  return lib_run() * 10 + IntSet_size(&s);
}
EOF
cd functor
printf 'out=mod.h\n' > automod.conf
"$exe" hub ordered.c setS.c intord.c set.c lib.c main.c
for f in lib main intord; do
  cc -std=gnu11 -Wall -Wextra -Werror -I. -c $f.c -o $f.o
done
cat > demo.c << 'EOF'
#include <stdio.h>
int run_main(void);
int main(void) { printf("%d\n", run_main()); return 0; }
EOF
cc -std=gnu11 -Wall -Wextra -Werror -c demo.c -o demo.o
cc -o demo lib.o main.o intord.o demo.o
test "$(./demo)" = "21"
cd ..

# export lists are checked: a name must be imported, and a template can't export
cat > notimp.c << 'EOF'
#define module notimp
#define import (foo)
#define export (baz)
#include "mod.h"
EOF
if "$exe" hub foo.c baz.c notimp.c 2>/dev/null; then
  echo "export: exporting a module that isn't imported should be rejected"
  exit 1
fi
cat > tmpl.c << 'EOF'
#define module tmpl, (T: type)
#define export (foo)
#include "mod.h"
EOF
if "$exe" hub foo.c tmpl.c 2>/dev/null; then
  echo "export: a template should not be able to export"
  exit 1
fi

# the example project in example/export, built and run as its README says
cd "$work"
cp -r "$here/../example/export" proj
cd proj
rm -f mod.h* deps.mk && rm -rf mods
"$exe" hub geom.c shapes.c report.c stack.c app.c run.c
for f in geom shapes report stack app run; do
  cc -std=c99 -Wpedantic -Wall -Wextra -Werror -I. -c $f.c -o $f.o
done
cc -o demo geom.o shapes.o report.o stack.o app.o run.o
test "$(./demo)" = "25 1 2 1"

echo "export: ok"
