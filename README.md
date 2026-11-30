# automod

Single-file ISO C99 tool (`automod.c`) that generates one `module.h` for a C project. Each source file declares its module and imports, then includes the generated header:

```c
#define module math
#define import (vec)
#include "module.h"
```

## Build and test

```sh
make          # builds ./automod
make check    # all of: test, test-c11, test-negative
make test     # example/c99: --typedefs=expand (default), strict C99 -Wpedantic
make test-c11 # example/c11: the same sources with --typedefs=c11, built as C99 without -Wpedantic
```

## Commands

```
automod hub   [-o .cmod/module.h] [--typedefs=expand|c11|forbid] files...   one module.h for the whole project
automod gen   [-r root] [-o outdir] files...  per-module headers + deps.mk
automod print file.c                          print one file's header
automod link  [-r root] [-e ext] entry.c files...
automod lsp                                   stub, not implemented
```

## Rules

- C is public by default: every non-`static` function, global, typedef, struct, union, and enum is exported.
- A line comment `// -- private` directly above a declaration keeps it out of the generated header.
- Type bodies (`struct`/`typedef`/`enum`) are emitted into every file that does not define them. A file that defines types other files use by value declares `#define fileid <name>` before `#include "module.h"`. Its types' bodies are then emitted into every other file of the project. Without `fileid`, a file's types are visible only to importers of its module. Bodies are sorted so a type comes after the types it uses by value.
- `fileid` names must be unique across the project. `fileid` is a macro in that file, so do not use `fileid` as an identifier there.
- Files in the same module see each other's symbols without importing.
- `import (a, b)` brings in the public symbols of modules `a` and `b`. A module's types must be imported too: importing `math` alone does not bring in `vec`'s types.
- Every struct, union, and enum defined in a module gets a generated typedef of its own name (`typedef struct Vec2 Vec2;`). Write `struct Vec2 {...};` and use `Vec2`. Do not typedef your own aggregates.

### Typedef modes

Set with `--typedefs=` on `hub`. Default `expand`.

- `expand` (default, strict C99): scalar typedefs such as `typedef unsigned int u32;` stay in the owning `.c` file. The header replaces `u32` with `unsigned int` in signatures and struct bodies. Function-pointer and array typedefs cannot be expanded, so using one in a public signature is an error. Aggregate typedefs (`typedef struct X {...} X;`) and typedefs that repeat a generated struct typedef are errors.
- `c11`: the header repeats every scalar typedef, and the source may repeat it identically. C11 allows identical redefinition. Under `-std=c99` this compiles with GCC if `-Wpedantic` is off, and with clang if `-Wno-typedef-redefinition` is set. Compile with `-std=c11` for the standard-conforming path.
- `forbid`: any typedef in a module source is an error.

## Private type pattern

A public type can be opaque to callers while the module works with its real fields. The public type reserves the size and alignment; the private type, hidden by `// -- private`, is what the module actually uses:

```c
struct Counter {                      /* public, stack-allocatable */
    union { char bytes[24]; long long align_ll; double align_d; void *align_p; } opaque;
};

// -- private
struct Counter_ {                     /* private, same size */
    long long total;
    int step;
    int count;
};

/* fails to compile if the private struct outgrows the public one */
extern char counter_fits[sizeof(struct Counter_) <= sizeof(struct Counter) ? 1 : -1];

void counter_tick(Counter *c) {
    struct Counter_ *p = (struct Counter_ *)c;
    p->total += p->step;
    p->count++;
}
```

The union gives the public type the alignment of the private one. C99 has no `_Alignas`. `counter_fits` fails to compile if the private type ever outgrows the public one.

## Known limits

- A type defined in a file without `fileid` cannot be used by value in other files of its module. Add `#define fileid` to the defining file.
- A file cannot use, by value, a type that depends by value on a type it defines itself, because the header is included at the top, before those types exist.
- Importing a module does not import the types of the modules it uses. If `stats` has a `struct Counter` member, a file that imports only `stats` cannot declare a `struct Histo` by value; it must also import `counter`.
- Anonymous aggregates (`typedef struct {...} Name;`) are rejected in `expand` mode. Write `struct Name {...};` instead.
- Heuristic lexer and top-level parser, not a compiler. K&R definitions and macro-generated declarations without a trailing `;` are not handled.
- Macros that appear in public signatures are not tracked.
