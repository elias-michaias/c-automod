#!/bin/sh
# build=: a comma-separated list of the build files to write (make, ninja, cmake, json).
# Each one describes the same objects, and each tool that's installed builds the same
# program from them. A format that isn't listed is removed, but only if automod wrote it.
set -e
exe=$1
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cp "$here"/source/app.c "$here"/source/main.c "$here"/source/vec.c .
printf 'out=mod.h\ntemplates=source\nunity=on\nunity_group=1\nbuild=make,ninja,cmake,json\n' > automod.conf
"$exe" hub vec.c app.c main.c
test -f deps.mk
test -f automod.ninja
test -f automod.cmake
test -f automod.json
grep -q '^AUTOMOD_UNITY = ' deps.mk
python3 -c 'import json; d = json.load(open("automod.json")); assert len(d["objects"]) == 3, d'
echo "build: files written ok"

if command -v ninja >/dev/null 2>&1; then
  ninja -f automod.ninja automod_objects >/dev/null
  cc -o demo unity/group0.o unity/group1.o unity/group2.o
  test "$(./demo)" = 4
  echo "build: ninja ok"
else
  echo "build: ninja not installed, skipped"
fi

if command -v cmake >/dev/null 2>&1; then
  cat > CMakeLists.txt << 'EOF'
cmake_minimum_required(VERSION 3.16)
project(automod_build C)
include(automod.cmake)
add_executable(demo ${AUTOMOD_SOURCES})
target_include_directories(demo PRIVATE ${CMAKE_CURRENT_LIST_DIR})
EOF
  cmake -S . -B cbuild >/dev/null
  cmake --build cbuild >/dev/null
  test "$(./cbuild/demo)" = 4
  echo "build: cmake ok"
else
  echo "build: cmake not installed, skipped"
fi

# the make file runs its own rule, so it's the one that's always here
rm -f unity/*.o demo
printf 'CFLAGS = -std=gnu11 -I.\ninclude deps.mk\nOBJS = $(AUTOMOD_UNITY)\ndemo: $(OBJS)\n\t$(CC) -o $@ $(OBJS)\n' > Makefile.test
make -f Makefile.test demo >/dev/null
test "$(./demo)" = 4
echo "build: make ok"

# just: a justfile imports automod.just. A rebuild with nothing changed compiles nothing,
# and touching one source compiles that object only.
if command -v just >/dev/null 2>&1; then
  printf 'out=mod.h\ntemplates=source\nunity=on\nunity_group=1\nbuild=just\n' > automod.conf
  "$exe" hub vec.c app.c main.c
  test -f automod.just
  grep -q '^automod-objects:' automod.just
  rm -f unity/*.o demo
  printf "import 'automod.just'\n\ndemo: automod-unity\n    cc -o demo unity/group0.o unity/group1.o unity/group2.o\n" > justfile
  just demo > just1.log
  test "$(./demo)" = 4
  test "$(grep -c '^CC' just1.log)" = 3
  just demo > just2.log
  test "$(grep -c '^CC' just2.log)" = 0
  sleep 1
  touch app.c
  just demo > just3.log
  test "$(grep -c '^CC' just3.log)" = 1
  rm -f justfile just1.log just2.log just3.log unity/*.o demo
  echo "build: just ok"
else
  echo "build: just not installed, skipped"
fi

# meson: the project calls subdir('automod') and uses dependency('automod')
if command -v meson >/dev/null 2>&1; then
  printf 'out=mod.h\ntemplates=source\nunity=on\nunity_group=1\nbuild=meson\n' > automod.conf
  "$exe" hub vec.c app.c main.c
  test -f automod/meson.build
  cat > meson.build << 'MESON'
project('automod_build', 'c', default_options: ['c_std=gnu11'])
subdir('automod')
executable('demo', dependencies: dependency('automod'))
MESON
  meson setup mbuild >/dev/null 2>&1
  meson compile -C mbuild >/dev/null 2>&1
  test "$(./mbuild/demo)" = 4
  rm -rf mbuild meson.build
  echo "build: meson ok"
else
  echo "build: meson not installed, skipped"
fi

# a meson file of the user's is never replaced
printf 'out=mod.h\ntemplates=source\nunity=on\nunity_group=1\nbuild=meson\n' > automod.conf
mkdir -p automod
printf '# mine\n' > automod/meson.build
! "$exe" hub vec.c app.c main.c 2>/dev/null
grep -q '^# mine$' automod/meson.build
rm -rf automod
echo "build: a meson file of the user's is kept"

printf 'out=mod.h\ntemplates=source\nunity=on\nunity_group=1\nbuild=json\n' > automod.conf
printf '# my own deps file\n' > deps.mk
"$exe" hub vec.c app.c main.c
test -f automod.json
! test -e automod.ninja
! test -e automod.cmake
test "$(cat deps.mk)" = '# my own deps file'
echo "build: a format that's dropped is removed, a user file stays"

for bad in 'build=make,autotools' 'build=' 'dispatch=maybe' 'typedefs=nope' 'build=make,,json'; do
  printf "out=mod.h\n$bad\n" > automod.conf
  if [ "$bad" = 'build=make,,json' ]; then
    "$exe" hub vec.c app.c main.c 2>/dev/null
  else
    ! "$exe" hub vec.c app.c main.c 2>/dev/null
  fi
done
echo "build: bad values are errors"

# a file names at most 32 modules: a longer list is refused, not a header that won't compile
mkdir cap && cd cap
for i in $(seq 1 33); do printf '#define module m%s\n#include "mod.h"\nint m%s_f(void) { return 1; }\n' $i $i > m$i.c; done
names=$(seq -s ', m' 1 33 | sed 's/^/m/')
printf '#define module many\n#define import (%s)\n#include "mod.h"\n' "$names" > many.c
printf 'out=mod.h\n' > automod.conf
if "$exe" hub m*.c many.c 2>err.txt; then echo "build: 33 imports should be refused"; exit 1; fi
grep -q 'at most 32 modules' err.txt
cd .. && rm -rf cap
echo "build: an import list over 32 is refused"
echo "build: ok"
