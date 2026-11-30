#!/bin/sh
# Forwarding macros under one dispatch mode. With a working mode the program prints
# 4; with dispatch=off the macros must not exist, so the program must not compile.
set -e
exe=$1
mode=$2
std=$3
here=$(cd "$(dirname "$0")" && pwd)
repo=$(dirname "$here")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here/dispatch/vec.c" "$here/dispatch/types.h" "$here/dispatch/app.c" "$here/dispatch/run.c" "$work/"
printf 'out=mod.h\ndispatch=%s\n' "$mode" > "$work/automod.conf"
cd "$work"
"$exe" hub vec.c app.c run.c
if [ "$mode" = off ]; then
  if cc $std -I. -c app.c -o /dev/null 2>/dev/null; then
    echo "dispatch=off: the forwarding macros should not exist"
    exit 1
  fi
  echo "dispatch=off: no forwarding macros, as configured"
  exit 0
fi
cc $std -Wpedantic -Wall -Wextra -Werror -I. -c app.c run.c
cc -o demo app.o run.o
test "$(./demo)" = 4
echo "dispatch=$mode: ok"
