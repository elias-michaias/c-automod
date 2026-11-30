#!/bin/sh
# templates=source: each instance is a <name>.c file in gen/ next to the header (gen= in
# automod.conf names another folder), compiled once and linked. The header declares its
# functions. Switching back to templates=inline removes the files.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cp "$here"/source/*.c "$here"/source/automod.conf .
"$exe" hub vec.c app.c main.c
test -f gen/vec_int.c
grep -q '#include "mods/vec_int.h"' mod.h
grep -q '^int vec_int_push(struct vec_int \*v, int x);' mods/vec_int.h
! grep -q 'static inline' mod.h mods/*.h
! test -e vec_int.c
for f in gen/vec_int.c app.c main.c; do
  cc -std=gnu11 -Wall -Wextra -Werror -I. -c $f -o $(basename ${f%.c}).o
done
cc -o demo vec_int.o app.o main.o
test "$(./demo)" = 4  # 2 from vec_int_size, 2 from a const pointer typedef
printf 'out=mod.h\ntemplates=source\ngen=src\n' > automod.conf
"$exe" hub vec.c app.c main.c
test -f src/vec_int.c
printf 'out=mod.h\ntemplates=inline\ngen=src\n' > automod.conf
"$exe" hub vec.c app.c main.c
test ! -e src/vec_int.c
echo "source: ok"
