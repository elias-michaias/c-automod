#!/bin/sh
# Signatures. `#define signature Ordered` declares one; `#define module IntOrd: Ordered`
# asserts it, and automod checks that the module defines what the signature declares.
# A signature is found by name, and importing one is an error.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
printf 'out=mod.h\n' > automod.conf
cp "$here"/sig/ordered.c "$here"/sig/intord.c "$here"/sig/app.c "$here"/sig/main.c .
"$exe" hub ordered.c intord.c app.c main.c
for f in app.c main.c; do cc -std=gnu11 -Wall -Wextra -Werror -I. -c $f -o ${f%.c}.o; done
cc -std=gnu11 -Wall -Wextra -Werror -I. -c intord.c -o intord.o
cc -o demo app.o main.o intord.o
test "$(./demo)" = -1
for f in "$here"/sig/bad/*.c; do
  cp "$f" bad.c
  if "$exe" hub ordered.c bad.c 2>/dev/null; then
    echo "sig: $(basename "$f") should be rejected"
    exit 1
  fi
done
cp "$here"/sig/sized.c "$here"/sig/box.c "$here"/sig/use.c .
"$exe" hub sized.c box.c use.c
echo "sig: ok"
