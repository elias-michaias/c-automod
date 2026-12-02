#!/bin/bash
# Compares the analyzer with clang on each case in cases/: every declaration and expression row must match clang's
# AST, with no body skipped. The cases are small C files that cover what the analyzer types. Needs clang on PATH.
HERE=$(cd "$(dirname "$0")" && pwd)
fail=0
for f in "$HERE"/cases/*.c; do
  name=$(basename "$f")
  out=$(cd "$HERE/cases" && python3 "$HERE/compare.py" "$name" 2>&1 | head -1)
  if echo "$out" | grep -q "0 only in clang, 0 only in the analyzer; 0 oracle gaps"; then
    echo "ok   $name"
  else
    echo "FAIL $name :: $out"
    fail=1
  fi
done
exit $fail
