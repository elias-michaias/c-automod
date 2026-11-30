#!/bin/sh
# fragments: off (the default) keeps each module's text in mod.h, with signatures in
# mods/. on puts the text in mods/<name>.h, which mod.h includes under the module's gate.
# Switching back removes the fragments.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cp "$here"/source/app.c "$here"/source/main.c "$here"/source/vec.c .

printf 'out=mod.h\ntemplates=source\n' > automod.conf
"$exe" hub vec.c app.c main.c
grep -q '^int vec_int_push(struct vec_int \*v, int x);' mod.h
! grep -q '#include "mods/' mod.h
test -e mods/vec_int.pub.sig
! test -e mods/vec_int.h
grep -q 'mods/vec_int.pub.sig' deps.mk
echo "fragments off: ok"

printf 'out=mod.h\ntemplates=source\nfragments=on\n' > automod.conf
"$exe" hub vec.c app.c main.c
grep -q '#include "mods/vec_int.h"' mod.h
! grep -q '^int vec_int_push' mod.h
grep -q '^int vec_int_push(struct vec_int \*v, int x);' mods/vec_int.h
head -1 mods/vec_int.h | grep -q 'automod: fragment of mod.h'
grep -q 'mods/vec_int.h' deps.mk
! grep -q 'pub.sig' deps.mk
! test -e mods/vec_int.pub.sig
cc -std=gnu11 -Wall -Wextra -Werror -I. -c gen/vec_int.c -o vec_int.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c app.c -o app.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c main.c -o main.o
cc -o demo vec_int.o app.o main.o
test "$(./demo)" = 4
echo "fragments on: ok"

printf 'out=mod.h\ntemplates=source\n' > automod.conf
"$exe" hub vec.c app.c main.c
! test -e mods/vec_int.h
test -e mods/vec_int.pub.sig
grep -q '^int vec_int_push(struct vec_int \*v, int x);' mod.h
echo "fragments: ok"
