#!/bin/sh
# clangd and clang read a file on its own, as an editor does: a template written as
# #define module vec, (T: type) or Set, (O: Ordered): SetS must parse in the header, and its
# dispatch forwarding macros must not replace the template's own definitions. The
# template's placeholder types go in a // -- private region, as vec's T does.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
if ! command -v clang >/dev/null 2>&1; then
  echo "clang: not installed, skipped"
  exit 0
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cp "$here"/clang/*.c "$here"/clang/*.h .
for d in off builtin; do
  printf "out=mod.h\ndispatch=$d\n" > automod.conf
  "$exe" hub ordered.c setS.c intord.c vec.c set.c app.c
  for f in vec.c set.c app.c intord.c; do
    clang -std=gnu11 -Wall -Wextra -Werror -fsyntax-only -I. "$f"
  done
  echo "clang: $d ok"
done
