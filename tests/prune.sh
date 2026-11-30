#!/bin/sh
# Pruning from the command line: a stale instance source goes, and so do stale
# module files (signatures and fragments). A file that isn't generated stays, and so
# does one generated for another header.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
repo=$(dirname "$here")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here/dispatch/vec.c" "$here/dispatch/types.h" "$here/dispatch/app.c" "$here/dispatch/run.c" "$work/"
printf 'out=mod.h\nfragments=on\n' > "$work/automod.conf"
cd "$work"
"$exe" hub vec.c app.c run.c
printf '/* automod: instance for mod.h, generated: do not edit */\n' > vec_gone.c
printf '/* automod: instance for other.h, generated: do not edit */\n' > other_gone.c
printf '/* my own file */\n' > mine.c
printf 'stale\n' > mods/gone.pub.sig
printf '/* automod: fragment of mod.h, generated: do not edit */\n' > mods/gone.h
printf '/* automod: fragment of other.h, generated: do not edit */\n' > mods/other_gone.h
printf '/* my own file */\n' > mods/mine.h
"$exe" hub vec.c app.c run.c
test ! -e vec_gone.c
test ! -e mods/gone.pub.sig
test ! -e mods/gone.h
test -e mods/other_gone.h
test -e mods/mine.h
test -e mods/vec_int.h
test -e other_gone.c
test -e mine.c
test ! -e vec_int.c
echo "prune (CLI): ok"
