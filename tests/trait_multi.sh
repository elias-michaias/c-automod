#!/bin/sh
# A trait family with two parameters, Conv(From, To), implemented by a template with two
# parameters, box(T, U). Each instance is its own trait and type: Conv_int_float and
# box_int_float. Needs c-trait's trait.h (unmodified):
#   C_TRAIT_H=/path/to/trait.h sh tests/trait_multi.sh AUTOMOD
set -e
exe=$1
if [ -z "$C_TRAIT_H" ]; then
  echo "trait-multi: skipped (set C_TRAIT_H to c-trait's trait.h)"
  exit 0
fi
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here"/trait_multi/* "$C_TRAIT_H" "$work/"
cd "$work"
"$exe" hub conv.c box.c app.c main.c
for f in app.c main.c; do
  cc -std=gnu11 -Wall -Wextra -Werror -I. -c $f -o ${f%.c}.o
done
cc -o demo app.o main.o
test "$(./demo)" = 72
echo "trait-multi: ok"
