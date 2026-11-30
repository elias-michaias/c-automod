# automod

automod generates one header, `mod.h`, from a project's C sources. Each file declares its module and imports, then includes it:

```c
#define module math
#define import (vec)
#include "mod.h"
```

Declarations, types, and macros are visible to importers. `// -- private` above a declaration keeps it out of the header. The editor side is in [lsp.md](lsp.md).

## Typedefs

automod has three typedef modes, set with `--typedefs=` or `typedefs=` in `automod.conf`. Start with the default, `expand`: it generates a typedef for every struct, union, and enum, so don't write those yourself. The other two modes, `c11` and `forbid`, are described below.

C keeps struct names in their own namespace. After `struct Vec2 { int x, y; };`, the bare name `Vec2` is an error until a typedef exists, and every file that uses the type needs one. Most projects write `typedef struct Vec2 Vec2;` by hand, once per type, in each header. automod writes it into `mod.h`, so `Vec2` works in any file that includes the header. Which files can use the type by value is covered in [Ownership and `fileid`](#ownership-and-fileid).

In `expand` mode, these are errors:

- `typedef struct X { ... } X;`, a typedef of a struct body. Write `struct X { ... };` instead.
- `typedef struct X X;`, which repeats the generated typedef.

`c11` mode accepts both. Under strict C99, its repeat hits the same redefinition problem described under [c11](#c11). `forbid` rejects every typedef in a module source.

Other typedefs (scalar, function-pointer, array) are not generated. You write them as usual, and the mode decides how the header carries them.

### `expand` (default)

Builds as strict C99 with `-std=c99 -Wpedantic -Werror`, on both gcc and clang.

- A scalar typedef is replaced by its underlying type in public declarations. `u32 get(void)` becomes `unsigned int get(void);` in `mod.h`. Importers also get `typedef unsigned int u32;`, so they can still write `u32` themselves. The defining file doesn't need it, because its own source declares it.
- A function-pointer or array typedef can't be expanded into a public signature. automod stops with `public signature uses a function-pointer or array typedef`. Pick one fix:
  - use `c11` mode,
  - put the declaration behind `// -- private`, which keeps it out of the header, or
  - wrap the type in a struct.

### `c11`

Use this mode when public signatures need typedef names, such as `void reg(cb f);` where `cb` is a function-pointer typedef. The header keeps the names.

The catch is in the defining file. `mod.h` is included at the top of every file, including the one that defines the typedef, and the header's prototypes need the typedef before the source line that defines it. So the defining file declares the typedef twice: once from `mod.h` and once from its own source. C11 allows an identical repeat. C99 doesn't, and the compilers disagree about how to report it:

| Compiler | Flags | Result |
|----------|-------|--------|
| gcc | `-std=c99` | builds, no warning |
| gcc | `-std=c99 -Wall -Wextra -Werror` | builds |
| gcc | `-std=c99 -Wpedantic` | warning |
| gcc | `-std=c99 -Wpedantic -Werror` | error |
| clang | `-std=c99` | warning: redefinition is a C11 feature |
| clang | `-std=c99 -Wall -Wextra -Werror` | error |
| clang | `-std=c99 -Wall -Wextra -Werror -Wno-typedef-redefinition` | builds |
| gcc or clang | `-std=c11 -Wpedantic -Werror` | builds |

For strict C99 builds, put a pragma in each defining file, before the include. It silences the repeat only for that compiler:

```c
#define module geom
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wtypedef-redefinition"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#include "mod.h"

typedef unsigned int u32;
```

The GCC pragma turns off `-Wpedantic` for that one file. The clang pragma is narrower and only silences the repeat. Both compile under `-std=gnu99 -Wpedantic -Werror` too. The `example/c11` project doesn't use the pragma; it builds as `-std=c99` without `-Wpedantic`, so clang prints warnings there and no errors.

### `forbid`

Any typedef in a module source is an error (`typedef not allowed (--typedefs=forbid)`). Structs, unions, and enums still get their generated typedefs. Use this when the project should have no typedefs of its own.

### In every mode

Redefining a typedef with a different type is an error. automod passes it through and the compiler reports it in the defining file (`conflicting types`).

### Which mode

- Strict C99, and no function-pointer names in public APIs: `expand`, the default.
- Function-pointer names in public APIs: `c11`. For strict C99 builds, add the pragma above to the defining files.
- No typedefs in module sources at all: `forbid`.

## Ownership and `fileid`

When `app` imports `geom`, it gets the full definitions of `geom`'s structs. Files of the same module can't use each other's types by value; they can use pointers (`struct Pt *`).

To use a type by value across files of one module, the defining file declares a unique id before the include:

```c
#define fileid geom_pt_c
#include "mod.h"
```

Limits:

- A file can't use another file's type by value when that type depends by value on a type the file defines itself. The header is included at the top, before those types exist.
- Importing a module doesn't import the modules it uses. If `stats` has a `Counter` member, a file importing only `stats` can't declare a `Histo` by value.
- `fileid` is a macro in its file, so don't use it as an identifier there.

## Parametric modules

A template is a module with type parameters. It isn't compiled on its own:

```c
/* vec.c */
#define module vec(T)
#include "mod.h" // IWYU pragma: keep

// -- private
#define T int   /* default for editing; every instance replaces it */

struct vec { T items[16]; int len; };
int vec_push(struct vec *v, T x) { /* ... */ }
```

The include is marked `// IWYU pragma: keep`: a template often uses none of the header's names, and clangd would otherwise warn that the include is unused.

A file declares its instances with one `#define instance` line, and imports the template by name:

```c
#define module app
#define instance (vec(int), vec(const char *))
#define import (vec)
#include "mod.h"
```

`import (vec)` brings in every instance of `vec` in the project, so `vec_int_push` and `vec_const_char_ptr_push` are visible. The declaring file doesn't have to be the only importer.

The two lines can come in either order. Both are needed: the instance line tells automod what to build, and the import line is what the compiler sees. A file with only the instance line gets the instances built, but can't use them.

- **Names.** An instance's name is the template name plus the arguments, joined with `_`: `vec(int)` is `vec_int`, and `vec(const char *)` is `vec_const_char_ptr`. `*` becomes `ptr` and `-` becomes `m`. Other punctuation separates words: `int[4]` is `int_4`.
- **Renaming.** Each name the template declares is renamed: `vec` becomes `vec_int`, and `vec_push` becomes `vec_int_push`. Those names must start with the template's name, `vec` or `vec_`. Anything else is an error, since two instances would define the same name.
- **Files.** Each instance is written to `mod.h`'s directory as `<name>.c`, and the build compiles it like any other module. Its `#line` directives point at the template, so errors and go-to-definition land there. The file's first line marks it as generated, so `automod hub *.c` and the language server skip it instead of loading it as a module.
- **Sharing.** Two files that declare the same instance get one module. Two different arguments with the same name, such as `vec(int *)` and `vec(int_ptr)`, are an error.
- **Declaring instances.** One `#define instance` per file. Separate the instances with commas, optionally in parentheses. `vec(int) as ints` names an instance yourself.
- **Importing.** Import a template by name, `(vec)`, or an instance by name, `(vec_int)`. Write `import (vec(int))` with arguments in the import line is an error, because the C compiler reads that line too.
- **`// -- private #define T int`** is the default for editing, so clangd can open the template alone. Instances drop it.

Limits:

- A parameter name is reserved inside the template: don't use it for a field or a variable.
- Parameters are types only, and a template can't declare instances.
- `automod hub` and `automod lsp` build instances. `gen`, `link`, and `print` refuse templates.
- A relative `#include` inside a template is resolved from the header's directory, where the instance is written. Keep the header beside the template, or move the included file next to the header.

## Preprocessing

By default (`--cpp=local`), a built-in preprocessor expands macros, `#if`, `defined`, `#` and `##`, and reads project headers for their macros. It doesn't read system headers, so a macro from one (such as `INT_MAX` in an array size) is unknown to it. For those projects use `--cpp=cc`, which runs the system preprocessor once with `--cpp-flags`; pass the same `-I` and `-D` flags the build uses.

A `#define` in a module's own file is exported under the same `#if` context. Exceptions: `module`, `import`, and `fileid` are not exported, nor are macros marked private or later `#undef`'d.

## Building the examples

`make check` builds and runs [`example/c99`](../example/c99/) (default mode), [`example/c11`](../example/c11/) (c11 mode, no `-Wpedantic`), the `--cpp=cc` path, the LSP test, and the negative tests.
