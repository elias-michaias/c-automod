#!/bin/sh
# Static trait dispatch across translation units. The template's impl is written with
# c-trait's def and registered in the instance, which is in the header, so a call in
# another file dispatches to it. Needs c-trait's trait.h (unmodified):
#   C_TRAIT_H=/path/to/trait.h sh tests/trait.sh AUTOMOD
set -e
exe=$1
if [ -z "$C_TRAIT_H" ]; then
  echo "trait: skipped (set C_TRAIT_H to c-trait's trait.h)"
  exit 0
fi
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here"/trait/* "$C_TRAIT_H" "$work/"
cd "$work"
"$exe" hub vec.c app.c main.c
cc -std=gnu11 -Wall -Wextra -Werror -I. -c app.c -o app.o
cc -std=gnu11 -Wall -Wextra -Werror -I. -c main.c -o main.o
cc -o demo main.o app.o
test "$(./demo)" = 3
echo "trait: ok"
