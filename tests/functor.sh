#!/bin/sh
# Functors: #define module Set, (O: Ordered): SetS takes a module that satisfies Ordered.
# #define IntSet Set(IntOrd) names the instance IntSet, so its symbols are IntSet_insert
# and so on, with O_ replaced by IntOrd_. The argument is checked at the call, and the
# functor's own result signature is checked on its body.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
printf 'out=mod.h\n' > automod.conf
cp "$here"/functor/ordered.c "$here"/functor/setS.c "$here"/functor/intord.c \
   "$here"/functor/set.c "$here"/functor/other.c "$here"/functor/app.c "$here"/functor/main.c .
"$exe" hub ordered.c setS.c intord.c set.c app.c main.c
for f in app.c main.c intord.c; do
  cc -std=gnu11 -Wall -Wextra -Werror -I. -c $f -o ${f%.c}.o
done
cc -o demo app.o main.o intord.o
test "$(./demo)" = "2 1"
for f in "$here"/functor/bad/*.c; do
  cp "$f" bad.c
  if "$exe" hub ordered.c setS.c intord.c set.c other.c bad.c 2>/dev/null; then
    echo "functor: $(basename "$f") should be rejected"
    exit 1
  fi
done
echo "functor: ok"
