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

automod is a module system for C. Each file says which module it belongs to and what it imports, and automod writes one `mod.h` that declares everything the project exports. There are no prototypes to keep in sync and no per-module headers. On top of that, it adds generic functions and types, checked interfaces, and functors, all compiling to plain C.

## Quick start

The example is the project in [`tests/cases/quickstart`](tests/cases/quickstart/). It has three sections, each a few module files. Build it with the `automod` binary that `make` builds:

```sh
make                                          # builds ./automod
printf 'out=mod.h\ndispatch=builtin\n' > automod.conf
./automod hub *.c                             # writes mod.h
cc -std=c99 -Wpedantic -Wall -Wextra -o app main.c even.c odd.c sets.c intord.c
./app
```

One command does all of it, with no config and no makefile: `./automod build -o app -std=c99 -Wpedantic -Wall -Wextra *.c`.

```
1 1 7
2 ints, 1 doubles, largest 4
2 distinct
```

### Dependencies that just work

Modules can depend on each other, even in a cycle, and a function can call any function its module can see, in another file or further down its own. Here `even` and `odd` import each other, and `odd.c` calls `steps` before defining it:

```c
/* even.c */
#define module even
#define import (odd)
#include "mod.h"

int is_even(int n) { return n == 0 ? 1 : is_odd(n - 1); }
```

```c
/* odd.c */
#define module odd
#define import (even)
#include "mod.h"

int is_odd(int n) { return n == 0 ? 0 : is_even(n - 1); }

/* steps is defined below the function that calls it */
int odd_steps(int n) { return is_odd(n) ? steps(n) : -1; }

int steps(int n) { return n <= 0 ? 0 : 1 + steps(n - 1); }
```

Order doesn't matter anywhere: the hub takes the files in any order, and an import list can name its modules in any order.

### Generics

A generic function or type takes type parameters after its name, and each set of types the program uses becomes one plain C instance. Generics live in any module, under any name. `num.c` declares a generic function, `max_of(T)`, and `vec.c` a generic type, `vec(T)`, with a function that takes it. A call names its types: `max_of(int)` is the instance `max_of_int`, and `vec_push(double)` is `vec_push_double`. The `// -- private` line gives the editor a placeholder type, which no instance includes.

```c
/* num.c */
#define module num
#include "mod.h"

// -- private
typedef int T;   /* for the editor only */

T max_of(T)(T a, T b) { return a > b ? a : b; }
```

```c
/* vec.c */
#define module vec
#include "mod.h"
#include <stdlib.h>

// -- private
typedef int T;   /* for the editor only */

struct vec(T) { T *items; int len, cap; };

int vec_push(T)(vec(T) *v, T x) {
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

### Module composition

`Ordered` is a signature: the names a module must define. `intord.c` asserts that `IntOrd` satisfies it, and automod checks that, reporting the line if it doesn't. `Set` is a functor, a module that takes a module: it builds a set over any `Ordered` module. `sets.c` applies it to `IntOrd` and names the result `IntSet`, so its functions are `IntSet_insert`, `IntSet_size`, and so on.

```c
/* ordered.c */
#define signature Ordered
typedef struct t t;
int compare(const t *a, const t *b);
```

```c
/* intord.c */
#define module IntOrd: Ordered
typedef int IntOrd_t;
int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x < *y ? -1 : *x > *y; }
```

```c
/* set.c */
#define module Set, (O: Ordered)
#include "mod.h"
#include <stdlib.h>

struct node {
    struct node *next;
    O_t key;
};
typedef struct node *t;
typedef O_t elem;

int insert(t *s, elem x) {
    t *p = s;
    while (*p && O_compare(&(*p)->key, &x) < 0)
        p = &(*p)->next;
    if (*p && O_compare(&(*p)->key, &x) == 0)
        return 0;
    {
        t n = malloc(sizeof *n);
        if (!n)
            return 0;
        n->key = x;
        n->next = *p;
        *p = n;
    }
    return 1;
}

int size(const t *s) {
    int n = 0;
    t p;
    for (p = *s; p; p = p->next)
        n++;
    return n;
}

void clear(t *s) {
    while (*s) {
        t next = (*s)->next;
        free(*s);
        *s = next;
    }
}
```

```c
/* sets.c */
#define module sets
#define import (Set, IntOrd)
#include "mod.h"

#define IntSet Set(IntOrd)

int count_distinct(void) {
    IntSet_t s = 0;
    IntSet_insert(&s, 3);
    IntSet_insert(&s, 1);
    IntSet_insert(&s, 3);
    int n = IntSet_size(&s);
    IntSet_clear(&s);
    return n;
}
```

### The program

`main.c` uses all three sections. Only the files with ordinary code are compiled: `num.c` and `vec.c` hold only generic code, whose instances are generated into `mod.h`, `set.c` is a functor, generated the same way, and `ordered.c` is a signature. The build files automod writes list exactly what to compile, so a real project doesn't keep this list by hand.

```c
/* main.c */
#define module app
#define import (sets, even, num, vec, odd)
#include "mod.h"
#include <stdio.h>

int main(void) {
    vec(int) nums = {0};
    vec(double) reals = {0};
    vec_push(int)(&nums, 3);    /* vec_push_int */
    vec_push(int)(&nums, 4);
    vec_push(double)(&reals, 2.5); /* vec_push_double */

    printf("%d %d %d\n", is_even(10), is_odd(7), odd_steps(7));
    printf("%d ints, %d doubles, largest %d\n", nums.len, reals.len,
           max_of(int)(nums.items[0], nums.items[1]));  /* max_of_int */
    printf("%d distinct\n", count_distinct());
    return 0;
}
```


## Features

**Headers that write themselves.** A file names its module and its imports, then includes `mod.h`. Functions can call each other across the files of a module in any order, with no declarations. Importers get what the module exports, and nothing else. [Modules](doc/language.md#modules)

**Generics for C.** Write a function or a type once with type parameters, `T max_of(T)(T a, T b)` or `struct vec(T)`, anywhere and under any name, and use it at any type: `max_of(double)` and `vec(int)` become their own typed C code, which the compiler checks like any other. Only what the program uses is generated. With `dispatch=builtin`, `max_of_(2.5, x)` and `vec_push_(&v, x)` pick the instance from the argument types. [Generics](doc/language.md#generics)

**Interfaces you can check.** A signature says what a module must define. The module asserts it on its own line, `#define module IntOrd: Ordered`, and automod reports a missing or mismatched function on that line. [Signatures](doc/language.md#signatures-and-functors)

**Functors.** Modules that take modules. `#define module Set, (O: Ordered): SetS` builds a set for any type that satisfies `Ordered`, and `#define IntSet Set(IntOrd)` gives the instance a name you can use: `IntSet_insert`, `IntSet_size`. [Functors](doc/language.md#functors)

**A live header in your editor.** `automod lsp` regenerates `mod.h` from unsaved buffers on every change, so importers see new code before you save. Go-to-definition goes to your `.c` files, and module errors show as diagnostics on their lines. [Editor](doc/editor.md)

**Visibility you control.** `// -- private` keeps a declaration out of the header. `#define export (geom)` lets a module's importers see one of its own imports, so a dependency reaches only the code that needs it. [Re-exporting](doc/language.md#re-exporting)

**Any build system.** The hub writes build files for make, ninja, CMake, Meson, just, xmake, and JSON for your own tool. Recompile only the files a change touches, or just keep it simple with a unity build. [Building](doc/build.md)

**One command to build.** `automod build` runs the hub and the compiler, so a project of automod packages builds with nothing else: no makefile, no config, and the compiler's flags are the command's own. [Building](doc/build.md#automod-build)

**Small and fast.** automod is one C file, its type analyzer included, linked only against the C library. A 50-module project regenerates its header in about 13 ms, and an unchanged project in a few milliseconds. [Performance](doc/performance.md)

**Standard C.** The generated code is strict C99, so `-std=c99 -Wpedantic -Werror` builds work. You can still write `auto`, `typeof`, and GNU statement expressions: the build lowers them to C99. [GNU and C23 forms](doc/language.md#gnu-and-c23-forms-in-c99)

## Documentation

| Document | Covers |
|----------|--------|
| [**Language guide**](doc/language.md) | Modules, types, generics, signatures, functors, and the naming rules |
| [**Building**](doc/build.md) | The build tools, rebuilds, and unity builds |
| [**Editor**](doc/editor.md) | Setup, live headers, go-to-definition, diagnostics, troubleshooting |
| [**Configuration**](doc/config.md) | Every `automod.conf` key, the commands, and the flags |
| [**Vendored packages**](doc/vendor.md) | Using another automod package from source, with your own prefix |
| [**Performance**](doc/performance.md) | Hub, editor, memory, and unity measurements |
| [**Internals**](doc/internals.md) | How it works: the preprocessor tricks, the scanner, and the type analyzer |

## Examples

The examples are projects under `tests/cases`, and the test suite builds and runs each one, so they stay working.

| Folder | Shows |
|--------|-------|
| [`tests/cases/quickstart`](tests/cases/quickstart/) | The quick start above |
| [`tests/cases/c99`](tests/cases/c99/) | A plain project in strict C99, with `-Wpedantic` |
| [`tests/cases/c11`](tests/cases/c11/) | The same project in `c11` typedef mode |
| [`tests/cases/generic_fn`](tests/cases/generic_fn/) | Generic functions and types in plain and generic modules, used across files, with static assertions on their types |
| [`tests/cases/param`](tests/cases/param/) | A generic type with a named compound argument, `vec(cstr)` |
| [`tests/cases/export`](tests/cases/export/) | Re-exports, and a generic type used through a re-export |
| [`tests/cases/functor`](tests/cases/functor/) | A functor, `Set`, over the `Ordered` signature, applied to `IntOrd` and named `IntSet` |
| [`tests/cases/vendor/project`](tests/cases/vendor/project/) | A vendored package, `pkg`, used through its prefix `lib` |
| [`tests/cases/autobuild`](tests/cases/autobuild/) | `automod build`: one command, no config, and the objects it caches |

## Testing

```sh
make check                    # every test
python3 tests/run.py functor  # one test, or several by name, or a prefix of their names
```

Every test is a project: a folder under `tests/cases` with a `test.py` beside its files, or a file `tests/lsp/test_*.py` that drives the editor server. The runner gives each test a scratch copy of its project, so the repo's folders don't change. [`tests/README.md`](tests/README.md) has the details.
