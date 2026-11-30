# Building

`automod hub` writes `mod.h` and the build files, and your build compiles the module files. Each module file includes `mod.h`, and nothing else from automod is needed:

```sh
automod hub vec.c app.c main.c
cc -std=gnu11 -Wall -Wextra -I. -c app.c main.c
cc -o app app.o main.o
```

Compile the module files only. A template's or signature's file isn't a program. Its code goes into `mod.h`, so there's nothing to compile for it. (With `templates=source`, the instances are files in `gen/`, and you do compile those; see [Layout](config.md#layout).)

## Build tools

`build=` in `automod.conf` picks the build files the hub writes. The default is `make`. Each file describes the same objects, so one project can be read by several tools.

| `build=` | file | Use it with |
|---|---|---|
| `make` | `.automod/deps.mk` | GNU make, through `include` |
| `ninja` | `.automod/automod.ninja` | ninja, through `subninja` |
| `cmake` | `.automod/automod.cmake` | CMake, through `include` |
| `meson` | `.automod/meson/meson.build` | Meson, through `subdir` |
| `just` | `.automod/automod.just` | just, through `import` |
| `json` | `.automod/automod.json` | any other tool, or a script that writes its own rules |

Automod writes and removes these files on each run. A format you leave out is removed on the next run. The Meson file is never replaced if you wrote it yourself, and the run stops before it writes anything.

Tested with GNU make, ninja, CMake, Meson 1.11, and just 1.59.

### make

```make
CFLAGS = -std=gnu11 -O2 -Wall -Wextra -Werror -I.
include .automod/deps.mk
OBJS = $(AUTOMOD_UNITY) main.o

app: $(OBJS)
	$(CC) -o $@ $(OBJS)
```

With `unity=off`, the module objects are in `.automod/deps.mk`, one line each, and you list them instead of `$(AUTOMOD_UNITY)`. `make -j` builds in parallel.

### ninja

```ninja
subninja .automod/automod.ninja
build app: link automod_objects
```

`automod_objects` is every object, and `automod_unity` is the groups when `unity=on`. The link rule is yours. The generated file has a compile rule that uses `cc` and `cflags` from the config.

### CMake

```cmake
include(.automod/automod.cmake)
add_executable(app ${AUTOMOD_SOURCES})
```

`AUTOMOD_SOURCES` is every object's source, and `AUTOMOD_UNITY_SOURCES` is the groups when `unity=on`.

### Meson

```meson
project('app', 'c', default_options: ['c_std=gnu11'])
subdir('.automod/meson')
executable('app', dependencies: dependency('automod'))
```

`subdir('.automod/meson')` defines the sources and the include folder, and `dependency('automod')` is what targets use. If some of your sources aren't module files, add them to the `executable` line: `executable('app', 'main.c', dependencies: dependency('automod'))`.

### just

```just
import '.automod/automod.just'

app: automod-objects
    cc -o app app.o main.o
```

Put your `justfile` next to the `.automod` folder, and import `.automod/automod.just`. `automod-objects` is every object, and `automod-unity` is the groups when `unity=on`. The compiler and flags are variables, so `just automod_cc=clang app` builds with another compiler.

just has no file dependencies, so each generated recipe checks its own inputs: it compiles an object when its source, or one of the modules it uses, is newer than the object. That's the same test make makes. Two differences from make:

- **Builds run one at a time.** just runs dependencies in order, so the objects compile in series. Use make or ninja for a parallel build.
- **It needs bash**, since the recipes are bash scripts.

### json

`.automod/automod.json` lists each object with `output`, `source`, `inputs`, and `order_only`, plus `unity_objects` and `header`. The paths are relative to the file. `order_only` inputs must exist but don't trigger a rebuild. A tool that reads the file needs to treat them that way.

## Rebuilds after an edit

A rebuild recompiles the objects that depend on what changed. Two kinds of change matter:

- **A body change** in a module, with its public declarations the same. Only that module's file is compiled again.
- **A public change**, such as a new declaration, a type, or a macro. The module's importers are compiled again too. Their dependencies are recorded per module, so a change to `foo` doesn't rebuild a file that never uses `foo`.

Make, ninja, and just record those per-module dependencies. With the default `fragments=off`, CMake and Meson depend on `mod.h` instead, so a public change rebuilds every object that includes it. That's slower in a large project, but it never misses a rebuild. With `fragments=on`, each module's code is in its own file under `.automod/mods/`, and `mod.h` only includes those files. CMake and Meson then record the same per-module dependencies as make, so incremental builds work with them too. `fragments=on` is still off by default, because it was slower in the functor benchmark (see [config.md](config.md#layout)).

Measured on a four-module project, `foo` ← `bar` ← `app`, plus an unrelated `qux`, with the default layout:

| Edit to `foo` | make, ninja, just | CMake, Meson |
|---|---|---|
| body only | `foo` | `foo` |
| public (a new declaration) | `foo`, `bar` | all four |

The cost of a rebuild is the cost of the objects it recompiles. Compile times for specific projects are in [performance.md](performance.md).

## Stamps

A module's object depends on the signature of each module it imports or sees. A file that imports a template sees every instance of it, and a file that imports a vendored package sees every module of it. Naming each of those would make `.automod/deps.mk` grow as files times instances, so the hub names a stamp instead: `stamps/<template>.stamp`, or `stamps/package-<NAME>.stamp` for a package. A stamp holds a hash of its members' names and signatures, and the hub writes it only when that hash changes. An object rebuilds when a stamp changes, which is when one of the members changes, so it rebuilds exactly when it would have with one dependency per member.

A file that sees only some of a template's instances still names those instances' signatures. A stamp is used only when a file sees all of its members. A stamp that no build file names is removed on the next run.

## Unity builds

With `unity=on`, the module files are compiled in groups, `.automod/unity/group<k>.c`, with `unity_group` modules in each. Headers and instance code are read and compiled once per group, not once per file. The program is the same. Only the build changes.

Use it for a large project of many small module files, where per-file compile overhead is a real cost, and only with a parallel build. It can only use as many cores as it has groups, so choose `unity_group` to leave about two groups per job. The best size depends on the project: about 4 for a small project, and 16 to 32 for a large one. [performance.md](performance.md#unity-builds) has the measurements, and you should measure your own build before you commit to a size.

Before you turn it on:

- **File-scope names must be unique across a group.** The files of a group share one translation unit, so `static` functions and variables, macros, and typedefs must not clash. A clash is a compile error. Rename one of them, or list its module in `unity_exclude`.
- **Per-file compile flags don't apply.** Every file in a group uses the group's flags. A file that needs its own `-D` or `-I` belongs in `unity_exclude`.
- **Link the groups, not the module objects.** A function defined in both would be a duplicate. Use `$(AUTOMOD_UNITY)` with make, or `automod_unity` with ninja.
- **A failing file fails its group.** The group's object isn't produced until the error is fixed, so anything that links it waits.
- **A group's header differs.** With `unity=on`, the header leaves a module's types out of the group that contains the module's own file, since that file defines them. A file compiled on its own still gets them from the header.
