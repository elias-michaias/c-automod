# Vendored packages

A project can use another automod package from source. Its files are copied into the project with every name it declares prefixed, so the package's `vec` and your `vec` never meet. The prefix is yours to choose, not the package's.

## Using a package

Put the package's folder in the project, then name it in `automod.conf`:

```
out=mod.h
vendor.my_vec=./vendor/foo
```

A package folder can also be a project of its own: with an `automod.conf` in it, it writes its own `mod.h` beside its files, so its files compile in the editor as they are. The copies leave that generated header out.

`vendor.PREFIX=DIR` names a package by its prefix, and the value is the package's folder. Each prefix is a key of its own, so a project can have several packages, and each one's prefix must be unique. Two prefixes that are equal, or where one is the other followed by `_`, are refused, since they'd name the same things. A line in the old `vendor=DIR as PREFIX` form is refused with the new form.

Run `automod hub` with your project's files, as usual. The hub renames the package's `.c` and `.h` files with the prefix into `.automod/vendor/PREFIX/`, and compiles them with your project. Your code uses the prefixed names:

```c
/* app.c */
#define module app
#define import (my_vec)
#include "mod.h"

int app_run(void) {
    my_vec(int) v = {{0}, 0};     /* the package's vec(int) */
    my_vec_int_push(&v, 3);
    return my_vec_int_total(&v);
}
```

A module the package calls `vec` is `my_vec` in your project, and its functions are `my_vec_push` and so on. Your own module can't use the prefix: `module my_vec` is refused.

## Importing a whole package

`package(NAME)` in an import list stands for every module of the package `NAME`, the prefix you configured:

```c
/* app.c */
#define module app
#define import (package(my_vec))
#include "mod.h"
```

It works in an export list too, where it passes the whole package on to the importers of the exporting module. As with any export, the module must import what it exports, so the two lines go together:

```c
#define import (package(my_vec))
#define export (package(my_vec))
```

`package(NAME)` doesn't count toward the 32-module limit on a file's import list. An unknown package name, or a package with no modules, is an error at the import line. A package's own files can't name a package, since their imports are the package's, so the hub refuses a package that does. In a project with vendored packages, `package` is a macro while the header is read, so a module there can't call a function named `package`.

In the header, the package is one marker, and each module of the package has one test on that marker, so the header doesn't grow with the package's size. The build side works the same way: a file that imports the whole package depends on the package's stamp, which changes when any member's signature does (see [build.md](build.md#stamps)).

## What the copies are

Each copy is the package's file with its names changed, and nothing else. A diff against the package shows only identifiers. The copy keeps the package's line numbers, so an error in the copy points at the same line of the package. Each copy ends with a line that says it's a copy and shouldn't be edited. `.automod/vendor/PREFIX/rename.map` lists every name that changed, and the macro calls that were expanded. `.automod/vendor/PREFIX/from` names the package's folder, so the editor's go-to-definition goes to the package's file, on the line that defines the name.

The hub writes the copies on every run. An edit to the package reaches your build on the next `automod hub`, and the language server picks it up when it regenerates the project.

The package's own `automod.conf` isn't read. Your project's settings apply to its copies, such as `dispatch`, `templates`, and `typedefs`. A package folder with its own `automod.conf` is still a separate project in the editor, and its `mod.h` is its own. Your project uses only the copies.

## Names the package declares

The renamer changes the names the package declares: functions, variables, types, enumerators, macros, module and signature names. It doesn't change a name the package only uses, such as a system function, and it doesn't change member names or labels. Declarations that don't define anything in the package, such as `int printf(...)`, are left alone.

File-scope macro calls that declare names, such as `DEFINE_ADD(int)` or `CJSON_PUBLIC(int)`, are replaced in the copy by their expansion, renamed, when the package defines the macro once. The copy keeps its line count, and the map lists each expansion. A macro the package defines in more than one platform branch, such as `CJSON_PUBLIC`, is left as written, and the declaration after it is read, so `CJSON_PUBLIC(tp_cJSON *) tp_cJSON_Parse(...)` works on every platform. So is a call to a macro from a header outside the package. Inside an expansion, a macro defined under a platform branch is left for the C compiler, so each platform still gets its own body.

The names of the C standard library, such as `printf`, `localtime`, `size_t`, and `stdout`, are never renamed, even where a platform branch of the package defines one for a system without it. sqlite does that for `localtime` on Windows CE.

Code in a `#ifdef __cplusplus` region is read for its references only: a name there that the C code declares is renamed, but the region's own declarations aren't collected. A header with C++ sections, such as lodepng's, still compiles as C and as C++ after renaming. The renamer reads C, so a C++ source file such as lodepng's `lodepng.cpp` isn't renamed; pass it only C files.

A tag the package only names, as in `struct timespec;` or `typedef struct stat stat_t`, is left as written. So is a header that stands in for a system header, such as a bundled `dirent.h` that a file also includes with `<>`. An X11-style `_XTYPEDEF_X` guard for one of the package's own types is renamed with it, so the system header defines its own type again.

## Internal names

By default every name a package declares gets the prefix. A package whose modules are its API, with other functions that only its own code calls, can keep those names as they are:

```
out=mod.h
vendor.lib=./vendor/foo
vendor.lib.names=modules
```

With `vendor.PREFIX.names=modules`:

- A module's name is prefixed, and so is each name the module declares that starts with the module's name followed by `_`, such as `vec` and `vec_push`. Those names are the module's API, renamed as in the default mode: `lib_vec` and `lib_vec_push`.
- Every other name the package declares keeps its spelling: a plain function such as `twice`, a helper with another prefix, a typedef, a macro, or a tag. Your project calls `twice` directly.
- A template's parameters, such as `T` in `vec, (T: type)`, aren't symbols, so they keep their spelling.
- The rename map lists only the names that changed, so the internal names appear in no map.

A plain module may declare internal names. A template can't: each instance would declare them again, so an internal name in a template must be private (`// -- private`), or the hub refuses it with the name and the module.

Internal names aren't prefixed, so they can clash with your own names, such as two functions called `twice`. The compiler reports the clash. Rename your own names, or use `all` for the package. The default is `all`, and `automod rename` always renames every name it's given.

## What's refused

The renamer stops, and writes nothing, when it can't tell what a name refers to:

- a call to a macro with two unconditional definitions, or a definition and an `#undef`: the renamer can't tell which one applies;
- a call to a macro the package defines, followed by a block;
- a quoted `#include` of a file in the package's folder that isn't passed in, which would leave its declarations unrenamed;
- a prefix that would collide with a name the package already uses;
- a declarator it can't read, such as a function pointer it can't name.

The hub also refuses a file of your own that's in the copy folder and isn't a copy, so your files there are never replaced.

## What's not covered yet

- **Clashes with your own names.** A function of yours named `my_vec_x` clashes with the package's `vec_x`, as two same-named functions would in any C project. With `names=modules`, an internal name of the package can clash with yours too (see [Internal names](#internal-names)). The compiler reports it. The fix is on your side: rename your code with `automod rename`, using a prefix of your own, which gives it a different set of names.
- **Packages that use `main`.** A module named `main` is refused, since `main` is a program's entry point. A library has no `main`.
- **Names the renamer can't see.** A name the package gets from a header that isn't in the folder, or from a macro defined outside it, is left as it is.
- **Alternative platform backends in one folder.** A folder can hold several backends that are never compiled together. A backend can use a system name that another backend defines, and then renaming breaks it. Raylib is an example: its GLFW sources define `GLXContext`, and its RGFW backend uses the system's. If package renaming isn't working, rename with your system's preprocessor, adding the flags of each build configuration: `automod rename --cpp=cc --cpp-flags=STRING --cpp-flags=STRING ...`, where each `--cpp-flags` is one configuration. The vendor path doesn't take these options yet, so rename the package with them and vendor the result.
- **Real libraries.** Which libraries the renamer has been run on, and how far each got, is in [Libraries it's been run on](#libraries-its-been-run-on). Alternative backends and some split releases still need a hand.

The renamer itself, `automod rename`, is documented in [config.md](config.md#commands). The tests are `tests/cases/rename`, which checks the renamer against clang's AST, and `tests/cases/vendor`, which checks the hub and the copies, and `tests/lsp/test_vendor.py`, which checks the editor's view of them. The times are in [performance.md](performance.md#vendored-packages).

## Libraries it's been run on

The renamer's output compiles and runs for each of these, and matches the original library's output.

- [nothings/stb](https://github.com/nothings/stb): stb_image, stb_image_write, stb_ds, stb_truetype, stb_rect_pack, stb_perlin, stb_vorbis
- [DaveGamble/cJSON](https://github.com/DaveGamble/cJSON)
- [richgel999/miniz](https://github.com/richgel999/miniz)
- [floooh/sokol](https://github.com/floooh/sokol): sokol_time.h
- [mackron/dr_libs](https://github.com/mackron/dr_libs): dr_wav, dr_mp3, dr_flac
- [mackron/miniaudio](https://github.com/mackron/miniaudio)
- [sqlite/sqlite](https://github.com/sqlite/sqlite): the amalgamation from sqlite.org
- [lvandeve/lodepng](https://github.com/lvandeve/lodepng): rename `lodepng.c` and `lodepng.h` in one call, since the C++ section depends on the header's macros
- [raysan5/raylib](https://github.com/raysan5/raylib): both desktop backends, GLFW and RGFW, rename with `--cpp=cc` and each configuration's flags, and compile, link, and run. The GLFW window was opened by hand, from a rename without these options.
- [madler/zlib](https://github.com/madler/zlib): the whole library. `contrib/crc32vx/crc32_vx_hooks.h` is passed to the renamer by name, since a conditional quoted include is refused.
- [troydhanson/uthash](https://github.com/troydhanson/uthash): `uthash.h`, `utlist.h` and `utarray.h`. `utstring.h` and `utstack.h` haven't been checked.
- [lua/lua](https://github.com/lua/lua): all of `src/` except `onelua.c`, which is the alternative single-file build.
- [libuv/libuv](https://github.com/libuv/libuv): the units CMake builds on Linux, from `src/` and `src/unix/`, renamed with `--cpp=cc`. `src/rtos` and `src/win` are left out.
- [pnggroup/libpng](https://github.com/pnggroup/libpng): every unit. The public `png_` names keep their spelling, since libpng builds them with `png_ ## name`.
- [PCRE2Project/pcre2](https://github.com/PCRE2Project/pcre2): the 8-bit library from its generated headers. The JIT and the programs with a `main` are left out.
- [libsdl-org/SDL](https://github.com/libsdl-org/SDL): the static library, `SDL3-static`, configured with `SDL_UNIX_CONSOLE_BUILD=ON` and without the X11, Wayland, ALSA, PulseAudio, PipeWire, OpenGL, and Vulkan backends. The 223 units of that target are renamed, with their headers. The test library's sources are left out, since the static library doesn't build them. The renamer takes `--cpp=cc` with the build's include paths and defines. The bundled `libm` defines `copysign`, `scalbn`, and 15 other public functions, and `SDL_stdlib.c` calls the system's, so those 17 names are passed with `--keep`. The renamed library links, and a probe of its surfaces, properties, memory streams, hashes, sorting, and strings prints what the original prints.
- [freetype/freetype](https://github.com/freetype/freetype): a subset of 14 units: `base` (including `ftmm.c` and `ftdebug.c`), `gzip`, the TrueType driver with `sfnt` and `psnames`, `psaux`, `pshinter`, and the smooth and raster renderers. `include/freetype/config/ftmodule.h` is reduced to those modules, so the other drivers aren't referenced. The probe loads a TrueType face, renders glyphs with the smooth renderer, and reads kerning. The renamed build's output matches the original's exactly. Other drivers, the CFF and Type 1 code, and the rest of the modules aren't built, so they're not verified.
