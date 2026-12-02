#!/bin/bash
# Runs compare.py on translation units of the real libraries in doc/vendor.md, found under $LIBS (default /tmp/libs).
# Each line is one translation unit: ok when the analyzer and clang agree on every declaration (up to the macro
# spelling buckets), and MISMATCH or ERROR otherwise. Some libraries need their generated headers first.
LIBS=${LIBS:-/tmp/libs}
HERE=$(cd "$(dirname "$0")" && pwd)
C="$HERE/compare.py"
run() {
  dir=$1; shift
  (cd "$LIBS/$dir" && out=$(timeout 900 python3 "$C" "$@" 2>&1); line=$(echo "$out" | head -1)
   if echo "$line" | grep -q "0 only in clang, 0 only in the analyzer; 0 oracle gaps"; then echo "ok       $dir $*"
   elif echo "$out" | grep -q "RuntimeError\|Traceback"; then echo "ERROR    $dir $* :: $(echo "$out" | grep -m1 'error\|RuntimeError' | cut -c1-160)"
   else echo "MISMATCH $dir $* :: $(echo "$line" | cut -c1-200)"; fi)
}
run cJSON -I. cJSON.c
run cJSON -I. cJSON_Utils.c
run stb -I. stbtu.c
run uthash -I src uttu.c
for f in "$LIBS"/zlib/*.c; do run zlib -I. -D_LARGEFILE64_SOURCE=1 "$(basename "$f")"; done
for f in "$LIBS"/lua/*.c; do b=$(basename "$f"); case $b in lua.c|luac.c|onelua.c) continue;; esac; run lua -I. "$b"; done
run libuv -I include -I src -I src/unix src/fs-poll.c
run libuv -I include -I src -I src/unix src/uv-common.c
run libuv -I include -I src -I src/unix -D_GNU_SOURCE src/unix/core.c
run libuv -I include -I src -I src/unix src/threadpool.c
run miniaudio -I. matu.c
run dr_libs -I. wavtu.c
run dr_libs -I. mp3tu.c
run dr_libs -I. flactu.c
run sokol -I. timetu.c
run raylib -I src src/raylib.h
run raylib -I src src/rtext.c
run raylib -I src src/rmodels.c
run raylib -I src src/rshapes.c
run raylib -I src src/rtextures.c
run raylib -I src src/rcore.c
run miniz -I. miniz.c
run pcre2 -I src -I "$LIBS/pcre2gen" -DHAVE_CONFIG_H -DPCRE2_CODE_UNIT_WIDTH=8 -DPCRE2_STATIC src/pcre2_compile.c
run pcre2 -I src -I "$LIBS/pcre2gen" -DHAVE_CONFIG_H -DPCRE2_CODE_UNIT_WIDTH=8 -DPCRE2_STATIC src/pcre2_match.c
