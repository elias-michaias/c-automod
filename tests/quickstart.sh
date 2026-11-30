#!/bin/sh
# The quick start in README.md, built and run as written: one template, two instances, and
# the dispatching vec_push. Only main.c is compiled, since a template's file isn't a program.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here"/../example/quickstart/* "$work"
cd "$work"
"$exe" hub vec.c main.c
cc -std=c99 -Wpedantic -Wall -Wextra -Werror -o app main.c
test "$(./app)" = "2 ints, 1 doubles, first 3"
echo "quickstart: ok"
