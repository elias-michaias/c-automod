#!/bin/sh
# package(NAME) in an import or export list: the vendored package's modules by name, tested
# through one test per package in the header. An importer depends on the package's stamp, so
# it rebuilds when a member's signature changes, and not when only a body changes. The
# refusals are checked: an unknown or empty package, a package's own files naming a package,
# an export without its import, a malformed package(), and the non-hub commands.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/vendor/foo"
cp "$here"/vendor/pkg/*.c "$work/vendor/foo/"
cd "$work"

printf 'out=mod.h\nvendor.lib=vendor/foo\n' > automod.conf
cat > app.c <<'EOF'
#define module app
#define import (package(lib))
#include "mod.h"
int app_run(void) {
  lib_vec(int) v = {{0}, 0};
  lib_vec_int_push(&v, 3);
  return lib_vec_int_total(&v) + lib_twice(4);
}
EOF
cat > mid.c <<'EOF'
#define module mid
#define import (package(lib))
#define export (package(lib))
#include "mod.h"
int mid_f(void) { return 1; }
EOF
cat > plain.c <<'EOF'
#define module plain
#include "mod.h"
int plain_f(void) { return 7; }
EOF
cat > run.c <<'EOF'
#define module run
#define import (app, plain, mid)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\n", app_run() + plain_f() + mid_f()); return 0; }
EOF
printf 'all: demo\nCFLAGS = -std=c99 -Wall -Wextra -Werror -I.\ninclude deps.mk\nOBJS := $(shell sed -n '"'"'s/^\\([^ ]*\\.o\\):.*/\\1/p'"'"' deps.mk)\ndemo: $(OBJS)\n\t$(CC) -o demo $(OBJS)\n%%.o: %%.c\n\t$(CC) $(CFLAGS) -c $< -o $@\n' > Makefile

"$exe" hub app.c mid.c plain.c run.c
make -s
test "$(./demo)" = 19
grep -q '^app.o: .*stamps/package-lib.stamp' deps.mk
! (grep '^app.o' deps.mk | grep -q 'mods/lib_')
echo "package: import and export through package(lib) build and run ok"

# what each edit rebuilds, as make sees it
rebuilt() {
  make -n | grep -- ' -c ' | sed 's/.* -o //' | LC_ALL=C sort | tr '\n' ' '
}
edit() {
  sed "$1" "$2" > "$2.tmp" && mv "$2.tmp" "$2"
}
# some make versions compare whole seconds: an edit made in the second of the last build
# wouldn't count as newer, so the test waits before each edit
settle() {
  sleep 2
  rm -rf snap && mkdir snap && cp -r mods stamps snap/
}
expect_rebuilt() {
  got=$(rebuilt)
  if [ "$got" != "$1" ]; then
    echo "package: rebuilt [$got], expected [$1]"
    make -n -d 2>&1 | grep 'newer than target' | head -20
    for f in snap/mods/lib_util.pub.sig mods/lib_util.pub.sig snap/stamps/package-lib.stamp stamps/package-lib.stamp; do
      echo "== $f"
      cat -A "$f"
    done
    exit 1
  fi
}

# a body change in the package: the package's copy alone
settle
edit 's/add_int(x, x)/add_int(x, x) + 0/' vendor/foo/util.c
"$exe" hub app.c mid.c plain.c run.c
expect_rebuilt ".cmod/vendor/lib/util.o "
make -s
echo "package: a body change rebuilds the package's copy alone ok"

# a new public function: the package's signature changes, so its importers rebuild
settle
printf 'int extra(void) { return 9; }\n' >> vendor/foo/util.c
"$exe" hub app.c mid.c plain.c run.c
expect_rebuilt ".cmod/vendor/lib/util.o app.o mid.o run.o "
make -s
echo "package: a signature change rebuilds its importers ok"

# a project module's body: that object alone, and not the modules that import it
settle
edit 's/return 7;/return 8;/' plain.c
"$exe" hub app.c mid.c plain.c run.c
expect_rebuilt "plain.o "
make -s
test "$(./demo)" = 20
echo "package: a body change in a project module rebuilds that module alone ok"

# the refusals, each with its message
expect_refused() {
  if "$exe" hub app.c mid.c plain.c run.c $3 > /dev/null 2>err.txt; then
    echo "package: $1 should be refused"
    exit 1
  fi
  grep -q "$2" err.txt
  rm -f $3
}
printf '#define module bad\n#define import (package(nope))\n#include "mod.h"\n' > bad.c
expect_refused "an unknown package" "package nope is not a vendor" bad.c
printf '#define module bad\n#define import (package())\n#include "mod.h"\n' > bad.c
expect_refused "an empty package()" "package takes a package name" bad.c
printf '#define module bad\n#define export (package(lib))\n#include "mod.h"\n' > bad.c
expect_refused "an export without its import" "export of package lib needs" bad.c
mkdir -p vendor/empty && printf 'int nothing;\n' > vendor/empty/only.h
printf 'out=mod.h\nvendor.lib=vendor/foo\nvendor.empty=vendor/empty\n' > automod.conf
printf '#define module bad\n#define import (package(empty))\n#include "mod.h"\n' > bad.c
expect_refused "a package with no modules" "package empty has no modules" bad.c
printf 'out=mod.h\nvendor.lib=vendor/foo\n' > automod.conf
mkdir -p vendor/nested && printf '#define module inner\n#define import (package(lib))\n#include "mod.h"\nint inner_f(void) { return 1; }\n' > vendor/nested/inner.c
printf 'out=mod.h\nvendor.lib=vendor/foo\nvendor.nest=vendor/nested\n' > automod.conf
if "$exe" hub app.c mid.c plain.c run.c > /dev/null 2>err.txt; then
  echo "package: a package importing a package should be refused"
  exit 1
fi
grep -q "can't import a package" err.txt
printf 'out=mod.h\nvendor.lib=vendor/foo\n' > automod.conf
rm -rf vendor/nested
if "$exe" print app.c > /dev/null 2>err.txt; then
  echo "package: package(NAME) outside the hub should be refused"
  exit 1
fi
grep -q "package(NAME) needs 'automod hub'" err.txt
echo "package: the refusals are reported ok"

# an importer that sees only the template depends on its stamp, and the package's stamp,
# which nothing names now, is removed
cat > app.c <<'EOF'
#define module app
#define import (lib_vec)
#include "mod.h"
int app_run(void) {
  lib_vec(int) v = {{0}, 0};
  lib_vec_int_push(&v, 3);
  return lib_vec_int_total(&v);
}
EOF
rm mid.c
cat > run.c <<'EOF'
#define module run
#define import (app, plain)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\n", app_run() + plain_f()); return 0; }
EOF
"$exe" hub app.c plain.c run.c
grep -q '^app.o: .*stamps/lib_vec.stamp' deps.mk
test ! -e stamps/package-lib.stamp
echo "package: a stamp no dependency names is removed ok"

echo "package: ok"
