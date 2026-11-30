<p align="center">
  <h1 align="center">c-automod</h1>
  <p align="center">A module system for C.</p>
  <p align="center">Forget about forward declarations, include order, and package collisions. Stop missing out on encapsulation, generics, interfaces, and module composition.</p>
</p>

<p align="center">
  <a href="https://github.com/elias-michaias/c-automod/actions/workflows/build.yml"><img src="https://github.com/elias-michaias/c-automod/actions/workflows/build.yml/badge.svg?branch=main" alt="build status"></a>
  <img src="https://img.shields.io/badge/implementation-single--file-brightgreen" alt="single file">
  <img src="https://img.shields.io/badge/standard-ISO%20C99-blue" alt="ISO C99">
  <a href="https://github.com/elias-michaias/c-automod"><img src="https://img.shields.io/github/stars/elias-michaias/c-automod?style=social" alt="GitHub stars"></a>
</p>

<p align="center">
  <a href="#quick-start">Quick start</a> &bull;
  <a href="#features">Features</a> &bull;
  <a href="doc/language.md">Language guide</a> &bull;
  <a href="doc/build.md">Building</a> &bull;
  <a href="doc/editor.md">Editor</a>
</p>

---

automod is a module system for C. Each file says which module it belongs to and what it imports, and automod writes one `mod.h` that declares everything the project exports. There are no prototypes to keep in sync and no per-module headers. On top of that, it adds generics, interfaces, and functors in good ole C.

## Quick start

Two files and a config. `vec.c` is a template: one definition that becomes a vector of any type. `main.c` uses it for `int` and `double`.

```c
/* vec.c */
#define module vec, (T: type)
#include "mod.h"
#include <stdlib.h>

// -- private
#define T int   /* for the editor only: every instance replaces T */

struct vec { T *items; int len, cap; };

int vec_push(struct vec *v, T x) {
    if (v->len == v->cap) {
        int cap = v->cap ? 2 * v->cap : 4;
        T *items = realloc(v->items, cap * sizeof *items);
        if (!items)
            return 0;
        v->items = items;
        v->cap = cap;
    }
    v->items[v->len++] = x;
    return 1;
}
```

```c
/* main.c */
#define module app
#define import (vec)
#include "mod.h"
#include <stdio.h>

int main(void) {
    vec(int) nums = {0};
    vec(double) reals = {0};
    vec_push(&nums, 3);       /* picks vec_int_push */
    vec_push(&reals, 2.5);    /* picks vec_double_push */
    printf("%d ints, %d doubles, first %d\n", nums.len, reals.len, nums.items[0]);
    return 0;
}
```

```sh
make                              # builds ./automod
printf 'out=mod.h\ndispatch=builtin\n' > automod.conf
./automod hub vec.c main.c        # writes mod.h
cc -std=c99 -Wpedantic -Wall -Wextra -o app main.c
./app                             # 2 ints, 1 doubles, first 3
```

Only `main.c` is compiled. `vec.c` has no `main`, and the two instances, `vec_int` and `vec_double`, are generated into `mod.h`. `vec_push` picks the right one from the type of its first argument.

For the editor, see [Editor](doc/editor.md): the server rewrites `mod.h` as you type.

## Features

**Headers that write themselves.** A file names its module and its imports, then includes `mod.h`. Functions can call each other across the files of a module in any order, with no declarations. Importers get what the module exports, and nothing else. [Modules](doc/language.md#modules)

**Generics for C.** Define a template once, and call it for any type: `vec(int)`, `vec(cstr)`, and `box(int, float)` each become their own typed instance. With dispatch on, `vec_push(&v, x)` statically selects the instance from the type of `v` at compile-time. [Templates](doc/language.md#templates)

**Interfaces you can check.** A signature says what a module must define. The module asserts it on its own line, `#define module IntOrd: Ordered`, and automod reports a missing or mismatched function on that line. [Signatures](doc/language.md#signatures-and-functors)

**Functors.** Modules that take modules. `#define module Set, (O: Ordered): SetS` builds a set for any type that satisfies `Ordered`, and `#define IntSet Set(IntOrd)` gives the instance a name you can use: `IntSet_insert`, `IntSet_size`. [Functors](doc/language.md#functors)

**A live header in your editor.** `automod lsp` regenerates `mod.h` from unsaved buffers on every change, so importers see new code before you save. Go-to-definition goes to your `.c` files, and module errors show as diagnostics on their lines. [Editor](doc/editor.md)

**Visibility you control.** `// -- private` keeps a declaration out of the header. `#define export (geom)` lets a module's importers see one of its own imports, so a dependency reaches only the code that needs it. [Re-exporting](doc/language.md#re-exporting)

**Any build system.** The hub writes build files for make, ninja, CMake, Meson, just, and JSON for your own tool. make, ninja, and just recompile only the files a change touches. Or just keep it simple with a unity build. [Building](doc/build.md)

**Small and fast.** automod is one C file, a 179 KiB binary linked only against the C library. A 50-module project regenerates its header in about 13 ms. [Performance](doc/performance.md)

**Standard C.** Strict C99 by default, so `-std=c99 -Wpedantic -Werror` builds work, but there are caveats. For many projects, you'll want `c11` mode. [Typedef modes](doc/language.md#typedef-modes)

## Documentation

| Document | Covers |
|----------|--------|
| [**Language guide**](doc/language.md) | Modules, types, templates, signatures, functors, and the naming rules |
| [**Building**](doc/build.md) | The build tools, rebuilds, and unity builds |
| [**Editor**](doc/editor.md) | Setup, live headers, go-to-definition, diagnostics, troubleshooting |
| [**Configuration**](doc/config.md) | Every `automod.conf` key, the commands, and the flags |
| [**Vendored packages**](doc/vendor.md) | Using another automod package from source, with your own prefix |
| [**Performance**](doc/performance.md) | Hub, editor, memory, and unity measurements |

## Examples

The examples are projects under `tests/cases`, and the test suite builds and runs each one, so they stay working.

| Folder | Shows |
|--------|-------|
| [`tests/cases/quickstart`](tests/cases/quickstart/) | The quick start above |
| [`tests/cases/c99`](tests/cases/c99/) | A plain project in strict C99, with `-Wpedantic` |
| [`tests/cases/c11`](tests/cases/c11/) | The same project in `c11` typedef mode |
| [`tests/cases/param`](tests/cases/param/) | Templates, with dispatch |
| [`tests/cases/export`](tests/cases/export/) | Re-exports and a template used through a re-export, with a README of editor experiments |

## Testing

```sh
make check                    # every test
python3 tests/run.py functor  # one test, or several by name, or a prefix of their names
```

Every test is a project: a folder under `tests/cases` with a `test.py` beside its files, or a file `tests/lsp/test_*.py` that drives the editor server. The runner gives each test a scratch copy of its project, so the repo's folders don't change. [`tests/README.md`](tests/README.md) has the details.
