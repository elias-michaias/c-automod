#!/bin/sh
# vendor.PREFIX=DIR: a package's files, renamed into .cmod/vendor/PREFIX/ by the hub. The
# project builds and runs with the copies; an upstream edit reaches the next run; a copy that
# the package no longer has is removed; a file of the user's is never replaced; and the
# configurations that would clash are refused.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/vendor/foo"
cp "$here"/vendor/pkg/*.c "$work/vendor/foo/"
cp "$here"/vendor/project/* "$work/"
cd "$work"

build_and_run() {
  rm -f app.o run.o vec.o util.o demo
  for f in .cmod/vendor/lib/*.c app.c run.c; do
    cc -std=c99 -Wall -Wextra -Werror -I. -c "$f" -o "$(basename "$f" .c).o"
  done
  cc -o demo vec.o util.o app.o run.o
  ./demo
}

"$exe" hub app.c run.c
test -f .cmod/vendor/lib/vec.c
test -f .cmod/vendor/lib/util.c
test -f .cmod/vendor/lib/rename.map
grep -q 'automod: vendored from vendor/foo as lib' .cmod/vendor/lib/vec.c
grep -q '^#define module lib_vec, (lib_T: type)' .cmod/vendor/lib/vec.c
test "$(build_and_run)" = 15
echo "vendor: copies built and run ok"

# an edit to the package reaches the next run
sed 's/int twice(int x) { return add_int(x, x); }/int twice(int x) { return add_int(x, x) + x; }/' vendor/foo/util.c > util.tmp && mv util.tmp vendor/foo/util.c
"$exe" hub app.c run.c
test "$(build_and_run)" = 19
echo "vendor: upstream edit reached the copy ok"

# a file the package no longer has is removed with its copy
mv vendor/foo/util.c util.c.saved
"$exe" hub app.c run.c 2>/dev/null || true
test ! -e .cmod/vendor/lib/util.c
mv util.c.saved vendor/foo/util.c
"$exe" hub app.c run.c
echo "vendor: stale copy removed ok"

# a file that isn't a copy is the user's, and is left alone
printf 'int mine(void) { return 0; }\n' > .cmod/vendor/lib/mine.c
"$exe" hub app.c run.c
grep -q 'int mine' .cmod/vendor/lib/mine.c
rm .cmod/vendor/lib/mine.c
echo "vendor: a file of the user's is kept ok"

# a copy replaced by a file of the user's is refused
cp .cmod/vendor/lib/vec.c vec.c.copy
printf 'int userfile(void);\n' > .cmod/vendor/lib/vec.c
if "$exe" hub app.c run.c 2>/dev/null; then
  echo "vendor: a replaced copy should be refused"
  exit 1
fi
cp vec.c.copy .cmod/vendor/lib/vec.c
"$exe" hub app.c run.c
echo "vendor: a replaced copy is refused ok"

# the configurations that would clash
cfg() { printf 'out=mod.h\n%s\n' "$1" > automod.conf; }
expect_refused() {
  if "$exe" hub app.c run.c > /dev/null 2>err.txt; then
    echo "vendor: $1 should be refused"
    exit 1
  fi
  grep -q "$2" err.txt
}
mkdir -p vendor/bar && cp vendor/foo/*.c vendor/bar/
cfg 'vendor.lib=vendor/foo
vendor.lib_x=vendor/bar'
expect_refused "a prefix and its extension" "would name the same things"
cfg 'vendor.lib=vendor/foo
vendor.lib=vendor/bar'
expect_refused "two lines with one prefix" "is given twice"
cfg 'vendor=vendor/foo'
expect_refused "the old form, without a prefix" "a package is vendor.PREFIX=DIR"
cfg 'vendor.2lib=vendor/foo'
expect_refused "a prefix that isn't an identifier" "needs an identifier as the prefix"
cfg 'vendor.lib=vendor/missing'
expect_refused "a missing folder" "is missing, or has no .c or .h files"
cfg 'vendor.lib=vendor/foo'
for name in lib_thing lib; do
  printf '#define module %s\n#include "mod.h"\nint %s_f(void) { return 1; }\n' "$name" "$name" > own.c
  if "$exe" hub own.c > /dev/null 2>err.txt; then
    echo "vendor: a module named $name should be refused"
    exit 1
  fi
  grep -q 'has the prefix of vendor lib' err.txt
done
rm own.c
echo "vendor: clashing configurations refused ok"

# a prefix dropped from the config takes its copies with it
cfg ''
"$exe" hub app.c run.c 2>/dev/null || true
test ! -e .cmod/vendor/lib/vec.c
test ! -e .cmod/vendor/lib/rename.map
echo "vendor: a prefix removed from the config takes its copies ok"

echo "vendor: ok"
