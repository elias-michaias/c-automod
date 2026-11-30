#!/bin/sh
# unity=on: the module files compile as unity/group<k>.c, several to a file. unity_group
# sets how many (0 for all), unity_exclude keeps modules out, and switching off removes
# the files. Each layout links and prints the same result.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cp "$here"/source/app.c "$here"/source/main.c "$here"/source/vec.c .

printf 'out=mod.h\ntemplates=source\nunity=on\n' > automod.conf
"$exe" hub vec.c app.c main.c
test -f unity/group0.c
grep -q 'unity group of mod.h' unity/group0.c
! test -e unity/group1.c
grep -q '^AUTOMOD_UNITY = ./unity/group0.o$' deps.mk
! grep -q '^app.o:' deps.mk
cc -std=gnu11 -Wall -Wextra -Werror -I. -c unity/group0.c -o group0.o
cc -o demo group0.o
test "$(./demo)" = 4
echo "unity: one group ok"

printf 'out=mod.h\ntemplates=source\nunity=on\nunity_group=1\n' > automod.conf
"$exe" hub vec.c app.c main.c
test -f unity/group2.c
! test -e unity/group3.c
grep -q '^AUTOMOD_UNITY = ./unity/group0.o ./unity/group1.o ./unity/group2.o$' deps.mk
rm -f demo unity/*.o
for g in unity/group*.c; do
  cc -std=gnu11 -Wall -Wextra -Werror -I. -c "$g" -o "${g%.c}.o"
done
cc -o demo unity/group0.o unity/group1.o unity/group2.o
test "$(./demo)" = 4
echo "unity: one module per group ok"

printf 'out=mod.h\ntemplates=source\nunity=on\nunity_exclude=app\n' > automod.conf
"$exe" hub vec.c app.c main.c
! grep -q 'app.c' unity/group0.c
grep -q '^app.o: ' deps.mk
rm -f demo unity/*.o app.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c unity/group0.c -o group0.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c app.c -o app.o
cc -o demo group0.o app.o
test "$(./demo)" = 4
echo "unity: excluded module ok"

printf 'out=mod.h\ntemplates=source\nunity=off\n' > automod.conf
"$exe" hub vec.c app.c main.c
! test -e unity/group0.c
! grep -q 'AUTOMOD_UNITY' deps.mk
grep -q '^app.o: ' deps.mk
rm -f demo unity/*.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c gen/vec_int.c -o vec_int.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c app.c -o app.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c main.c -o main.o
cc -o demo vec_int.o app.o main.o
test "$(./demo)" = 4
echo "unity: off ok"

printf 'out=mod.h\nunity=maybe\n' > automod.conf
! "$exe" hub vec.c app.c main.c 2>/dev/null
printf 'out=mod.h\nunity=on\nunity_group=many\n' > automod.conf
! "$exe" hub vec.c app.c main.c 2>/dev/null
echo "unity: bad values are errors"
echo "unity: ok"
