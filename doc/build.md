# Build times

This covers how a build with automod takes time, and what `unity=on` changes. Unity builds are opt-in; the default is `unity=off`, one object per module file, and nothing here changes that. The numbers were measured on a 6-core, 12-thread AMD Ryzen 5 3600 with the benchmark in `bench/features.py`; they're ratios to look at, not targets. The full medians are in `bench/results/unity-sweep.json`.

## What a build does

Each module file includes `mod.h`, and `mod.h` is the same for every file. With `unity=off`, every module file is its own compile: the header is read once per file, and each file compiles the code of the instances it sees. `deps.mk` names, for each module object, the files it depends on: the signatures or fragments of the modules it imports and sees. A change to a module's public text rebuilds the files that depend on it. A change to a function body rebuilds only that file.

With `unity=on`, the module files are grouped into `unity/group<k>.c`, `unity_group` modules to a group (16 by default). The build files (`deps.mk` by default, see [Build tools](#build-tools)) name the group objects, and each group depends on its members' sources and on everything they depend on. A group is one compiler process, and it reads the header once per member but compiles each shared instance once.

## Parallel builds

Build with `make -j` and the number of cores or threads. A separate build can use every core, since each file is its own job. A unity build can only use as many cores as it has units, so the unit count matters more than the unit size.

The table is at 200 modules, compile time in seconds, six jobs, median of three runs. Bold is the fastest unit size for that row.

**`-O0`**

| scenario | files | off | unit 4 | unit 8 | unit 16 | unit 32 | all in one |
|---|---|---|---|---|---|---|---|
| dispatch, inline | 21 | 0.40 | **0.31** | 0.55 | 1.00 | 1.25 | 1.25 |
| dispatch, source | 21 | 1.09 | 0.67 | 0.74 | **0.73** | 1.38 | 2.44 |
| functors, inline | 403 | 2.31 | 1.07 | 0.93 | **0.83** | 0.89 | 3.35 |
| functors, source | 403 | 3.06 | 1.61 | 1.33 | **1.24** | 1.24 | 5.32 |
| plain, inline | 200 | 1.34 | 0.96 | 0.96 | 0.94 | **0.89** | 4.07 |
| signatures, inline | 201 | 0.54 | 0.16 | 0.11 | 0.08 | **0.06** | 0.18 |
| templates, inline | 21 | 0.14 | **0.08** | 0.12 | 0.22 | 0.26 | 0.27 |
| templates, source | 21 | 0.77 | 0.35 | **0.27** | 0.27 | 0.38 | 1.02 |

**`-O2`**

| scenario | files | off | unit 4 | unit 8 | unit 16 | unit 32 | all in one |
|---|---|---|---|---|---|---|---|
| dispatch, inline | 21 | 0.39 | **0.32** | 0.55 | 1.01 | 1.25 | 1.29 |
| dispatch, source | 21 | 1.35 | **0.93** | 1.14 | 1.26 | 2.27 | 3.05 |
| functors, inline | 403 | 2.63 | 1.36 | 1.21 | **1.07** | 1.19 | 4.24 |
| functors, source | 403 | 3.37 | 1.88 | 1.57 | **1.49** | 1.58 | 6.82 |
| plain, inline | 200 | 2.33 | **2.04** | 2.13 | 2.16 | 2.04 | 9.43 |
| signatures, inline | 201 | 0.63 | 0.25 | 0.19 | 0.16 | **0.14** | 0.55 |
| templates, inline | 21 | 0.13 | **0.07** | 0.11 | 0.19 | 0.23 | 0.24 |
| templates, source | 21 | 0.89 | **0.44** | 0.38 | 0.35 | 0.63 | 1.31 |

What the tables say:

- **Units should be at least as many as jobs.** The 21-file projects have 6 units at size 4, one per job, and they're fastest there. At size 16 they have 2 units, and two units leave four cores idle, so they're slower than the separate build.
- **Large projects want units of 16 to 32.** That's 13 to 25 units for 400 files, which keeps every core busy.
- **One unit is always the slowest.** It's a single compiler process, so the other cores do nothing. At `-O2` the all-in-one functor build takes 4.2 s, against 1.1 s at size 16.
- **More cores help both layouts.** With 12 jobs (threads, not cores) the 200-module functor build takes 1.8 s with separate files and 0.7 s at size 16, against 2.3 s and 0.8 s with 6 jobs.
- **A unit of one module is a little slower than separate files**, 5 to 9% in the benchmark. The gain comes from grouping, not from the wrapper.

Choosing a size: aim for about two units per job, then measure. For a project with N module files and J jobs, N / (2·J) is a starting guess. For 21 files on 6 jobs that gives 2, but a size of 4 was faster than 2 in all four 21-file scenarios (for example 0.31 s against 0.38 s for dispatch, inline, at `-O0`). For 200 to 400 files, 16 to 32 was the best range. Measure with your own build before you commit to a size.

## Memory

Compiling a unit takes memory, and in a parallel build every running job takes its own. The peak resident size of one `cc -O2` process, for the functor project (403 modules, inline instances):

| layout | peak per process |
|---|---|
| separate, largest file | 44 MiB |
| unit of 4 modules | 33 MiB |
| unit of 16 modules | 33 MiB |
| unit of 32 modules | 33 MiB |
| all 403 in one unit | 1403 MiB |

Memory is the reason not to use one unit for a large project. The all-in-one build is a single 1.4 GiB compile, and it can't be split across jobs. Units of 16 to 32 need 33 MiB per job, so eight jobs in parallel use about 264 MiB.

## Rebuilds after an edit

The cost of a rebuild is the cost of the object that has to be compiled again.

- **A body change in one module** (the public text is the same). A separate build recompiles one file: 15 ms at `-O2` for that module in this project. The unit that holds it recompiles 19 ms at size 4, 31 ms at size 16, and 47 ms at size 32. An all-in-one unit takes 4.1 s.
- **A public change** (a declaration, a type, a macro). Every file or unit that depends on the module rebuilds. A unit that holds a dependent is recompiled as a whole, so a public change can cost more in a unit build. The benchmark doesn't measure this case.
- **An edit to a template** rebuilds the units that hold its instances.

Which objects rebuild after a public change depends on the build file, and only with `unity=off`. Make, ninja, and just record each module's dependencies, the modules it sees, so a public change to `foo` rebuilds `foo` and the modules that import it, and nothing else. CMake and Meson make every object depend on `mod.h`, so the same change rebuilds every object. Measured on a four-module project (`foo` ← `bar` ← `app`, plus an unrelated `qux`), a public change to `foo` rebuilt `foo` and `bar` with make, ninja, and just, and all four objects with CMake and Meson. A body-only change rebuilt `foo` in all four. Bazel isn't run here, but its library lists every header as an input of each compile, so expect the CMake and Meson behavior.

## Things to know before turning unity on

- **Names must not clash across the files of a unit.** A unit is one translation unit, so `static` functions and variables, macros, and typedefs from different modules must be unique within it. A clash is a compile error, and the fix is to rename one name or to list the module in `unity_exclude`.
- **Per-file compile flags don't survive.** Every file in a unit compiles with the unit's flags. A file that needs its own `-D` or `-I` should be in `unity_exclude`.
- **Don't link module objects and group objects together.** A function would be defined twice. Link the groups only: `$(AUTOMOD_UNITY)` for make, `automod_unity` for ninja.
- **A failing file fails its unit.** A compile error in one module means the unit's object isn't produced, so the unit, and anything that links it, waits until the error is fixed.
- **The header differs.** With `unity=on` the header leaves a module's types out of any unit that contains the module's own file. A file compiled alone still gets them from the header, so per-file compiles keep working.

## Build tools

`build=` in `automod.conf` chooses which build files `automod hub` writes. It's a comma-separated list, and each file describes the same objects, so one project can be consumed by several tools at once. The default is `build=make`.

| `build=` | file | use it with |
|---|---|---|
| `make` | `deps.mk` | GNU make |
| `ninja` | `automod.ninja` | ninja, through `subninja` |
| `cmake` | `automod.cmake` | CMake, through `include` |
| `meson` | `automod/meson.build` | Meson, through `subdir` |
| `bazel` | `BUILD.bazel` | Bazel, as a `cc_library` |
| `just` | `automod.just` | just, through `import` |
| `json` | `automod.json` | any other tool, or a script that writes its own rules |

Each file names the same objects: one per module file (`unity=off`), or one per unity group (`unity=on`). Automod writes and removes these files, and it stops before writing anything if a file of the same name is yours and not automod's (`automod/meson.build` and `BUILD.bazel`). A format that's left out is removed on the next run.

Once the build files exist, the setup is a few lines in your own build file. Run `automod hub` before the build tool; the build files describe what that run produced.

### Meson

In the project's `meson.build`:

```meson
project('app', 'c', default_options: ['c_std=gnu11'])
subdir('automod')
executable('app', dependencies: dependency('automod'))
```

`subdir('automod')` defines the sources and the include folder, and `dependency('automod')` is what targets use. If some of your sources aren't module files, add them to the `executable` line: `executable('app', 'main.c', dependencies: dependency('automod'))`. Meson tracks the headers each source includes, so a change to `mod.h` rebuilds the sources that include it.

Tested with Meson 1.11, both layouts, including a rebuild after an edit. The file lists sources, not the module graph: Meson tracks the headers each object includes, which is `mod.h`, so a public change rebuilds every object, as it does with CMake.

### Bazel

Bazel needs `rules_cc` for `cc_library`. In `MODULE.bazel`, add `bazel_dep(name = "rules_cc", version = "...")` with a version you use. Then, in a `BUILD.bazel` that uses the library:

```starlark
cc_binary(
    name = "app",
    deps = ["//:automod"],  # or the label of the folder automod wrote into
)
```

The generated `BUILD.bazel` is one `cc_library` named `automod`. Its `includes` exports the folder, so other packages can `#include "mod.h"`. The module files of a unity group are `textual_hdrs`, since the group includes them. Every module file has to be in that folder's package: a subfolder with its own `BUILD` file isn't part of it. The `cflags` in `automod.conf` become the library's `copts`.

Not run here: Bazel isn't installed in the test environment, so the file's contents are checked by `tests/build.sh`, but a build with Bazel is untested. Treat this format as the least proven of the six.

### ninja

With `build=ninja`, write a `build.ninja` of your own that includes the generated file:

```ninja
subninja automod.ninja
build app: link automod_objects
```

`automod_objects` is every object automod builds, and `automod_unity` is the groups. The `link` rule is yours. The generated file has a compile rule, `automod_cc`, that uses `cc` and `cflags`. Touching `mod.h` rebuilds nothing, and touching one module rebuilds its group.

### CMake

With `build=cmake`, include the generated file, then add its sources to a target:

```cmake
include(automod.cmake)
add_executable(app ${AUTOMOD_SOURCES})
```

`AUTOMOD_SOURCES` is the object sources, and `AUTOMOD_UNITY_SOURCES` the groups when `unity=on`. Each source's `OBJECT_DEPENDS` lists its signatures or fragments, and `mod.h`. CMake has no order-only dependencies, so `mod.h` is a plain dependency there: any public change rebuilds every object (see [Rebuilds after an edit](#rebuilds-after-an-edit)). That's slower in a large project, but it never misses a rebuild.

### make

A minimal Makefile:

```make
CFLAGS = -std=gnu11 -O2 -Wall -Wextra -Werror -I.
include deps.mk
OBJS = $(AUTOMOD_UNITY) main.o

app: $(OBJS)
	$(CC) -o $@ $(OBJS)
```

`AUTOMOD_UNITY` holds the group objects when `unity=on`. With `unity=off`, each module's object is a line of its own, and you list those objects instead. A module's line names its source, so `make` compiles it with the ordinary `%.o: %.c` rule. `make -j` compiles in parallel. A group is rebuilt only when one of its members, or a module it depends on, changes: touching one module of a 3-group build rebuilt one group.

If a path has spaces, use a rule with quoted names, since make's built-in `%.o: %.c` rule passes `$@` and `$<` unquoted: `%.o: %.c` then `\t$(CC) $(CFLAGS) -c -o "$@" "$<"`. ninja quotes its paths itself.

### just

With `build=just`, import the generated file from your `justfile`, which sits in the same folder:

```just
import 'automod.just'

app: automod-objects
    cc -o app app.o main.o
```

`automod-objects` is every object, and `automod-unity` is the groups when `unity=on`. The link recipe is yours. `automod_cc` and `automod_cflags` are variables, so `just automod_cc=clang app` builds with another compiler.

just has no file dependencies, so the generated recipes do the checking themselves: each object's recipe compiles when its source or one of its dependencies is newer than the object, which is the test make makes. Like make's `|`, the header isn't checked. Two things are different from make:

- **Builds run one at a time.** just runs dependencies in order, so `just app` compiles the objects in series. For a parallel build, use `make -j` or ninja.
- **It needs bash.** The recipes are bash scripts, so this format assumes a Unix-like shell.

Tested with just 1.59. The recipes use `import` and `[private]`, which older versions of just may not have.

### json

`automod.json` lists each object: `output`, `source`, `inputs`, and `order_only`, plus `unity_objects` and the `header`. Its paths are relative to the file. A tool that builds from it needs to know that `order_only` inputs must exist but don't trigger a rebuild, as make's `|` does.

### Checking the outputs

`tests/build.sh` writes each format from the same project and builds with each tool that's installed. The make check is always run; ninja, cmake, just, and meson are skipped when they're missing. Bazel's file is only checked for its contents.

## Memory and time for the benchmark machine

Numbers come from `bench/features.py`, which runs `cc -c` on each unit, with the same flags as the Makefile above. They don't include linking, the hub, or the rest of a project's build, and absolute times depend on the machine. Use them to pick a unit size, then measure your own build.
