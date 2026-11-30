# automod

automod generates one header, `mod.h`, from a project's C sources. Each file declares its module and imports, then includes it:

```c
#define module math
#define import (vec)
#include "mod.h"
```

Declarations, types, and macros are visible to importers. `// -- private` above a declaration keeps it out of the header. The editor side is in [lsp.md](lsp.md).

## Typedefs

Every `struct`, `union`, and `enum` gets a generated typedef of its own name. Write `struct Vec2 { ... };` and use `Vec2`; don't typedef your own aggregates.

`--typedefs=` (or `typedefs=` in `automod.conf`) picks how other typedefs are handled:

- **`expand`** (default): works in strict C99 with `-Wpedantic`. Scalar typedefs such as `typedef unsigned int u32;` are replaced by their underlying type in the header. Function-pointer and array typedefs can't be used in public signatures, and aggregate typedefs are an error.
- **`c11`**: the header keeps scalar and function-pointer typedef names, and your `.c` file may repeat them. C11 allows identical redefinition. Under `-std=c99`, GCC accepts the repeat without `-Wpedantic`; Clang needs `-Wno-typedef-redefinition` with `-Werror`. Use `-std=c11` for a conforming build.
- **`forbid`**: any typedef in a module source is an error.

In every mode, redefining a typedef with a different type is an error. Struct bodies are never repeated.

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
