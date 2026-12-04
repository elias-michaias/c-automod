#!/bin/bash
# Compares automod cpp's canonical output with gcc. Each case in cases/ is compiled to assembly directly, with
# gcc -std=gnu11 -S -O0, and its canonical output is compiled the same way; the two assembly files must be identical.
# NAME.flags, when present, holds the flags for every compile (the canonical output keeps the library includes, so
# its compile needs the -I directories too): a shell line, so $(pkg-config ...) works. A glib case is
# skipped when glib-2.0 isn't installed. A case with NAME.profile beside it reads system headers, so its expansions
# are the profile's compiler's: it runs only with that gcc version. Needs gcc on PATH and the automod binary built in
# the repository.
HERE=$(cd "$(dirname "$0")" && pwd)
AUTOMOD="$HERE/../../automod"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0
# the profile's compiler: a case that reads system headers (NAME.profile beside it) expands their macros as the
# profile's gcc does, so it is compared only when the host gcc is that version
profile_gnuc=$(grep -o '"#define __GNUC__ [0-9]*' "$HERE/../../profile.h" | head -1 | grep -o '[0-9]*$')
host_gnuc=$(gcc -dumpversion 2>/dev/null | cut -d. -f1)
gcc_is_gcc=0
gcc --version 2>/dev/null | head -1 | grep -qi 'clang' || gcc_is_gcc=1
# the profile is x86_64 Linux's gcc: its system headers are elsewhere on other machines
case "$(gcc -dumpmachine 2>/dev/null)" in
  x86_64*linux*) ;;
  *) gcc_is_gcc=0 ;;
esac
# whether two files are the same (cmp isn't on every system: MSYS2's base has cksum)
same() {
  if command -v cmp >/dev/null 2>&1; then
    cmp -s "$1" "$2"
  else
    [ "$(cksum < "$1")" = "$(cksum < "$2")" ]
  fi
}
for f in "$HERE"/cases/*.c; do
  name=$(basename "$f")
  base=${name%.c}
  if [ -f "$HERE/cases/$base.profile" ] && { [ "$gcc_is_gcc" != 1 ] || [ "$host_gnuc" != "$profile_gnuc" ]; }; then
    echo "skip $name (reads system headers: needs x86_64 Linux gcc $profile_gnuc, the profile's compiler)"
    continue
  fi
  case $base in
    glib*)
      if ! command -v pkg-config >/dev/null 2>&1 || ! pkg-config --exists glib-2.0 gobject-2.0; then
        echo "skip $name (glib-2.0 is not installed)"
        continue
      fi
      ;;
  esac
  flags=""
  if [ -f "$HERE/cases/$base.flags" ]; then
    flags=$(cd "$HERE/cases" && eval echo "$(cat "$HERE/cases/$base.flags")")
  fi
  if ! (cd "$HERE/cases" && gcc -std=gnu11 -w $flags -S -O0 -o "$TMP/orig.s" "$name"); then
    echo "FAIL $name :: gcc cannot compile the case"
    fail=1
    continue
  fi
  if ! (cd "$HERE/cases" && CC=gcc "$AUTOMOD" cpp $flags "$name" > "$TMP/$name"); then
    echo "FAIL $name :: automod cpp failed"
    fail=1
    continue
  fi
  # the -I directories are relative to the cases folder: the canonical output is compiled from the temporary folder
  absflags=$(echo "$flags" | sed -E "s#(^| )-I([^/ ][^ ]*)#\\1-I$HERE/cases/\\2#g")
  if ! (cd "$TMP" && gcc -std=gnu11 -w $absflags -S -O0 -o ours.s "$name"); then
    echo "FAIL $name :: gcc cannot compile the canonical output"
    fail=1
    continue
  fi
  if same "$TMP/orig.s" "$TMP/ours.s"; then
    echo "ok   $name"
  else
    echo "FAIL $name :: assembly differs from gcc's"
    fail=1
  fi
  rm -f "$TMP/$name" "$TMP/orig.s" "$TMP/ours.s"
done
exit $fail
