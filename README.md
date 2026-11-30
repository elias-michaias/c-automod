# automod

Single-file ISO C99 tool (`automod.c`) that generates one `mod.h` for a C project. Each source file declares its module and imports, then includes the generated header:

```c
#define module math
#define import (vec)
#include "mod.h"
```

## Build and test

```sh
make          # builds ./automod
make check    # all of: test, test-c11, test-cpp, test-negative
make test     # example/c99: --typedefs=expand (default), strict C99 -Wpedantic
make test-c11 # example/c11: the same sources with --typedefs=c11, built as C99 without -Wpedantic
make test-cpp # the example scanned with --cpp=cc, using the system preprocessor
make test-lsp # drives automod lsp with a scripted client
```

## Commands

```
automod hub   [-o .cmod/mod.h] [--typedefs=expand|c11|forbid] [--cpp=local|cc] [--cpp-flags=STRING] files...
automod gen   [-r root] [-o outdir] files...  per-module headers + deps.mk
automod print file.c                          print one file's header
automod link  [-r root] [-e ext] entry.c files...
automod lsp                                   stub, not implemented
```

## Rules

- C is public by default: every non-`static` function, global, typedef, struct, union, and enum is exported.
- A line comment `// -- private` directly above a declaration keeps it out of the generated header.
- Doc comments (`/** */`, `/*! */`, and `///`) directly above a public declaration, type, or macro are copied into `mod.h` just above it, so editors show them on hover.
- Every copied item is preceded by `#line <origin line> "<origin file>"`, so compiler errors and tools point at the source file, not the header.
- Macros are part of the interface too. A `#define` in a module's own file is copied into the header under the same `#if` context, so importers see it. `#define module`, `#define import`, and `#define fileid` are the only exceptions. A macro later `#undef`'d in its file is not exported.
- Type bodies (`struct`/`typedef`/`enum`) are emitted into every file that does not define them. A file that defines types other files use by value declares `#define fileid <name>` before `#include "mod.h"`. Its types' bodies are then emitted into every other file of the project. Without `fileid`, a file's types are visible only to importers of its module. Bodies are sorted so a type comes after the types it uses by value.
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

## Language server

`automod lsp` speaks LSP over stdio. It reads `automod.conf` from the workspace root; it can also take `-o` and `--typedefs=`, and command-line options win over the file. Without file arguments it scans the workspace for `.c` files.

`automod.conf` is one `key=value` per line, and `#` starts a comment:

```
# automod.conf
out=mod.h
typedefs=c11  # the header repeats identical typedefs
```

- It keeps unsaved buffers. Every edit regenerates the header from them, so importers see new declarations before anything is saved.
- It answers `textDocument/definition` for top-level names (functions, types, macros, typedefs, globals) with their source location, from a symbol file written next to the header. It doesn't guess at fields or locals, which are ambiguous from the header alone.
- Every item in the header carries a `#line` directive pointing at its source, so any position in `mod.h` maps back to a source line.

For `gd` in an editor, clangd is the better resolver: it knows about locals, fields, and shadowing. The recommended setup asks clangd first and rewrites any answer that lands in `mod.h` through the `#line` map. It falls back to automod's symbol table only when clangd has nothing. A stale `mod.h` in clangd is caught by checking that the identifier at the mapped position is the one under the cursor.

- The server forks a child to regenerate, so memory is freed each time. It uses POSIX calls (`fork`, `waitpid`, `opendir`) on POSIX systems, and the Windows build regenerates in-process.
- It doesn't run other features (diagnostics, completion, hover).

`make test-lsp` drives the server with a scripted client (`tests/lsp_check.py`).

## Preprocessing

Declarations are read after macro expansion, so macro-generated declarations, macro array sizes, and macro type aliases all appear in the header. The default `--cpp=local` runs the built-in preprocessor. `--cpp=cc` runs `cc -E` instead, when a project depends on system headers or on heavy `#if` logic.

## Known limits

- A type defined in a file without `fileid` cannot be used by value in other files of its module. Add `#define fileid` to the defining file.
- A file cannot use, by value, a type that depends by value on a type it defines itself, because the header is included at the top, before those types exist.
- Importing a module does not import the types of the modules it uses. If `stats` has a `struct Counter` member, a file that imports only `stats` cannot declare a `struct Histo` by value; it must also import `counter`.
- Anonymous aggregates (`typedef struct {...} Name;`) are rejected in `expand` mode. Write `struct Name {...};` instead.
- The built-in preprocessor (`--cpp=local`, the default) expands macros, `#if`/`#ifdef`, `defined`, `#`, and `##`. It reads project headers only for their macros, and it does not read system headers. A macro from a system header (such as `INT_MAX` in an array size) is unknown to it, and the generated header then fails to compile. Use `--cpp=cc` for those cases.
- `--cpp=cc` runs the system preprocessor once for all module files, with `--cpp-flags` passed through. Pass the same `-I` and `-D` flags the build uses. The generated header then depends on those flags.
- Heuristic top-level parser, not a compiler. K&R definitions are not handled.
