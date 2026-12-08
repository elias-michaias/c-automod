# Building

`automod hub` writes `mod.h` and the build files, and your build compiles what the build files list. For a small project of plain modules, that's just the module files:

```sh
automod hub vec.c app.c main.c
cc -std=gnu11 -Wall -Wextra -I. -c app.c main.c
cc -o app app.o main.o
```

Some files are compiled from a generated copy instead, and some have nothing to compile; [Generated sources](#generated-sources) says which. The build files below always name the right source, so use one of them, or read `.automod/automod.json`, rather than keep the list by hand.

## automod build

`automod build` runs the hub and the compiler, so a project of automod packages builds with one command and no build file:

```sh
automod build -o app -std=c99 -Wall -Wextra *.c
```

The flags are the compiler's, as they are for the compiler: `-Wall`, `-O2`, `-g`, `-I`, `-D`, `-std=`. The ones the hub reads (`-I`, `-D`, `-std=`) go to it too, so its own preprocessor sees what the build sees. `-o` names the program; the hub's own `-o` is `automod hub`'s. No `automod.conf` is needed, and one is read when there is one.

The hub writes the header and its list of sources, and the compiler compiles and links them. Each object is cached under `.automod/build`, keyed by its source and what it reads, so:

- an unchanged build recompiles nothing;
- an edit recompiles one object, and relinks;
- a change to the flags recompiles them all.

`CC` names the compiler, as it does for any build. A compile error is the compiler's own, at its own line, and the build stops there.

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
| `xmake` | `.automod/xmake/rules/automod.lua` | xmake, through a package's `rules/` folder |

Automod writes and removes these files on each run. A format you leave out is removed on the next run. The Meson file is never replaced if you wrote it yourself, and the run stops before it writes anything.

Tested with GNU make, ninja, CMake, Meson 1.11, just 1.59, and xmake 3.1.

### xmake

The `xmake` format writes an xmake rule for a target whose sources are automod modules. The rule runs the hub before the target's sources compile, so `xmake`, `xmake build`, and `xmake install` always build what the sources say, and it compiles the objects the hub's own build file names. It ships in a package's `rules/` folder, so a package that is automod code gives its users `add_rules("@automod/automod")`:

```lua
add_repositories("local-repo " .. path.join(os.scriptdir(), "repo"))
add_requires("automod")

target("app")
    set_kind("binary")
    add_packages("automod")
    add_rules("@automod/automod")
    add_files("*.c")
```

with the package at `repo/packages/a/automod/`: its `xmake.lua` is a header-only package that installs its `rules/` folder, and `rules/automod.lua` is what `build=xmake` writes there:

```lua
package("automod")
    set_kind("library", {headeronly = true})

    on_install(function (package)
        os.cp(path.join(package:scriptdir(), "rules"), package:installdir())
        os.cp(path.join(package:scriptdir(), "xmake.lua"), package:installdir())
    end)
```

The target's own sources are the hub's to build, so `add_files` names the module files and the rule takes over: a module file's object is the hub's copy of it, and a template's or a signature's is none at all. A change to a module file reaches the next `xmake` without a configure step. The rule takes these options in `set_values`:

| `set_values` | What it does |
|---|---|
| `automod` | the hub's binary. `automod` in `PATH` by default |
| `automod.files` | the module files to pass to the hub, as paths or globs. Every `.c` of the target by default |
| `automod.flags` | flags to pass to the hub, such as `--cpp=cc` |
| `automod.root` | where the hub runs: the folder with `automod.conf`. The project directory by default |

A build whose hub fails stops with the hub's own message. `tests/cases/xmake` builds the quickstart this way, and the monomorphized build under `.automod/mono/` is what the rule uses when `monomorphize=on`.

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

## Generated sources

The hub writes a copy of some files to `.automod/units/`, with the same name, and the build compiles the copy instead of the file. The copy has the same lines, so errors and debug info point at your file, and it leaves out the file's own top includes, which the header reads for it ([Includes](language.md#includes)). A file is compiled from its copy when:

- it declares generic code, or belongs to a module that does;
- it uses `auto`, `typeof`, or a GNU statement expression, which the copy writes out in C99;
- its module is `#define unprefixed`, so the copy has the prefixed names.

Some files have no code of their own to compile: a file with only generic code (its instances are generated where they're used), a functor (generated for each application), and a signature. With `templates=source`, each instance is a file of its own under `.automod/gen/` (see [Layout](config.md#layout)).

### The monomorphized build

With `monomorphize=on`, the default, the hub writes a second set of build files under `.automod/mono/`, beside its own copies of the sources, in which every dispatch call (`vec_push_(&v, x)`) is a direct call to its instance. That build is strict C99 with no `_Generic` or GCC builtins, whatever `dispatch` is set to. Use `.automod/mono/deps.mk` (or the other formats there) in place of `.automod/deps.mk` to build it. Your sources and `mod.h` keep the dispatch calls, so the editor still reads them. `monomorphize=off` skips it.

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

A file that imports a module with generic code sees every instance of it, and a file that imports a vendored package sees every module of it. Naming each of those as a dependency would make the build files grow as files times instances, so the build names one stamp per generic, `.automod/stamps/<name>.stamp`, or per package, `stamps/package-<NAME>.stamp`, instead. A stamp changes exactly when one of its members' public declarations does, so an object rebuilds exactly when it would with one dependency per member.

## Unity builds

With `unity=on`, the module files are compiled in groups, `.automod/unity/group<k>.c`, with `unity_group` modules in each. Headers and instance code are read and compiled once per group, not once per file. The program is the same. Only the build changes.

Use it for a large project of many small module files, where per-file compile overhead is a real cost, and only with a parallel build. It can only use as many cores as it has groups, so choose `unity_group` to leave about two groups per job. The best size depends on the project: about 4 for a small project, and 16 to 32 for a large one. [performance.md](performance.md#unity-builds) has the measurements, and you should measure your own build before you commit to a size.

Before you turn it on:

- **File-scope names must be unique across a group.** The files of a group share one translation unit, so `static` functions and variables, macros, and typedefs must not clash. A clash is a compile error. Rename one of them, or list its module in `unity_exclude`.
- **Per-file compile flags don't apply.** Every file in a group uses the group's flags. A file that needs its own `-D` or `-I` belongs in `unity_exclude`.
- **Link the groups, not the module objects.** A function defined in both would be a duplicate. Use `$(AUTOMOD_UNITY)` with make, or `automod_unity` with ninja.
- **A failing file fails its group.** The group's object isn't produced until the error is fixed, so anything that links it waits.

