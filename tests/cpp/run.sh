#!/bin/bash
# Compares automod cpp's canonical output with gcc. Each case in cases/ is compiled to assembly directly, with
# gcc -std=gnu11 -S -O0, and its canonical output is compiled the same way; the two assembly files must be identical.
# NAME.flags, when present, holds the flags for every compile (the canonical output keeps the library includes, so
# its compile needs the -I directories too): a shell line, so $(pkg-config ...) works. A glib case is
# skipped when glib-2.0 isn't installed. Needs gcc on PATH and the automod binary built in the repository.
HERE=$(cd "$(dirname "$0")" && pwd)
AUTOMOD="$HERE/../../automod"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0
for f in "$HERE"/cases/*.c; do
  name=$(basename "$f")
  base=${name%.c}
  case $base in
    glib*)
      if ! pkg-config --exists glib-2.0 gobject-2.0; then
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
  if ! (cd "$HERE/cases" && "$AUTOMOD" cpp $flags "$name" > "$TMP/$name"); then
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
  if cmp -s "$TMP/orig.s" "$TMP/ours.s"; then
    echo "ok   $name"
  else
    echo "FAIL $name :: assembly differs from gcc's"
    fail=1
  fi
  rm -f "$TMP/$name" "$TMP/orig.s" "$TMP/ours.s"
done
exit $fail
