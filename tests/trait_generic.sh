#!/bin/sh
# A generic trait family implemented by a template. Into(T) is a template whose
# instances are the traits Into_int, Into_float; vec(T) implements Into(T) for its own
# element type. The call to Into(int) comes from a template body, and only.c sees
# vec(int) without importing Into, so the trait's visibility follows the instance.
# Needs c-trait's trait.h (unmodified):
#   C_TRAIT_H=/path/to/trait.h sh tests/trait_generic.sh AUTOMOD
set -e
exe=$1
if [ -z "$C_TRAIT_H" ]; then
  echo "trait-generic: skipped (set C_TRAIT_H to c-trait's trait.h)"
  exit 0
fi
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here"/trait_generic/* "$C_TRAIT_H" "$work/"
cd "$work"
"$exe" hub into.c vec.c app.c only.c main.c
for f in app.c only.c main.c; do
  cc -std=gnu11 -Wall -Wextra -Werror -I. -c $f -o ${f%.c}.o
done
cc -o demo app.o only.o main.o
test "$(./demo)" = "7 5"
echo "trait-generic: ok"
