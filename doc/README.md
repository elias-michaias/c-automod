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

## Preprocessing

By default (`--cpp=local`), a built-in preprocessor expands macros, `#if`, `defined`, `#` and `##`, and reads project headers for their macros. It doesn't read system headers, so a macro from one (such as `INT_MAX` in an array size) is unknown to it. For those projects use `--cpp=cc`, which runs the system preprocessor once with `--cpp-flags`; pass the same `-I` and `-D` flags the build uses.

A `#define` in a module's own file is exported under the same `#if` context. Exceptions: `module`, `import`, and `fileid` are not exported, nor are macros marked private or later `#undef`'d.

## Building the examples

`make check` builds and runs [`example/c99`](../example/c99/) (default mode), [`example/c11`](../example/c11/) (c11 mode, no `-Wpedantic`), the `--cpp=cc` path, the LSP test, and the negative tests.
