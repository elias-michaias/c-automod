# Language guide

This covers what goes in a module's files: what other files see, and how types, templates, signatures, and functors work. Building is in [build.md](build.md), settings and commands are in [config.md](config.md), and the editor is in [editor.md](editor.md).

## Modules

A module is a set of files that share a name. Each file says which module it belongs to, which modules it uses, and includes the generated header:

```c
#define module math
#define import (vec)
#include "mod.h"

int math_f(void) { return math_g() + 1; }  /* math_g is in math_b.c: same module, no import */
```

There are no prototypes to write. `mod.h` is generated from all of a module's files, so any file of the module can call a function defined in another file, in either order.

### What importers see

An import brings in the declarations of the imported module: its functions, types, and macros. Only the modules a file imports are visible to it. If `app` imports `vec`, `app` sees `vec`'s declarations, and nothing that `vec` imports.

### Import lists

An import list names what the file uses, and each entry takes one of these forms:

- `vec`, the whole module, as before.
- `vec::*`, also the whole module.
- `vec::push`, one public symbol: its function or type, plus what that needs (types, macros, includes).
- `vec::{push, pop}`, several symbols of one module.

```c
#define module app
#define import (vec::push, math::{add}, gfx::*, shapes)
#include "mod.h"
```

The importer sees each picked symbol and what it needs, and the module's other declarations stay hidden. A call to `pop` in that file doesn't compile. A symbol that's missing, a missing module, an empty or unclosed `{}`, a `::` with no name after it, and a template's symbol are all refused. A name with a dot, such as `vec.push`, is refused too. The header never expands the list, because `::`, `*`, and `{}` aren't valid in a preprocessor expression. The hub writes each file's imports as macros of its own, and the gates test those.

A file can import at most 32 modules by name. A template imported by name counts as one module, however many instances it has, so a file that needs many modules should import the template that holds them. `package(NAME)` in the list stands for a whole vendored package and doesn't count toward the limit; see [vendor.md](vendor.md#importing-a-whole-package).

Put `// -- private` above a declaration to keep it to its own module:

```c
// -- private
int cache_slot(int key) { return key & 15; }
```

`// -- private begin` and `// -- private end` mark a region. Helpers that importers shouldn't call go there.

### Re-exporting

`#define export (geom)` passes imports on. A file that imports the module also sees the modules it exports, as though it had imported them:

```c
#define module shapes
#define import (geom, stats)
#define export (geom)
#include "mod.h"
```

A file that imports `shapes` sees `geom`, but not `stats`. Each exported name must be one of the module's own imports, or a functor instance the module applies itself (see [Functors](#functors)). Exports pass on transitively: if `top` imports `shapes`, and `shapes` exports `geom`, `top` sees `geom` too.

## Types

### Structs, unions, and enums

By default, each `struct`, `union`, and `enum` gets a typedef in `mod.h`. After `struct Vec2 { int x, y; };`, the name `Vec2` works in every file that includes the header. Don't write those typedefs yourself: `typedef struct X { ... } X;` and `typedef struct X X;` are errors in the default mode. Other typedefs, such as scalar, function-pointer, and array typedefs, are yours to write.

Importers get the full definitions of an imported module's types, so they can use them by value.

### Using types across files of one module

Files of the same module can use each other's types through pointers (`struct Pt *`). To use a type by value across files of one module, the defining file gives itself a unique id before the include:

```c
#define fileid geom_pt_c
#include "mod.h"
```

A file can't use a type by value when that type contains, by value, a type the file itself defines, because the header is included before the file's own types exist.

### Typedef modes

`typedefs=` in `automod.conf` (or `--typedefs=`) picks how typedefs of other kinds reach the header. The default is `expand`, which is strict C99.

- **`expand`** (default). A scalar typedef is replaced by its underlying type in public declarations. `u32 get(void)` becomes `unsigned int get(void);` in the header, and importers also get `typedef unsigned int u32;`. A function-pointer or array typedef can't be expanded, and the hub stops with `public signature uses a function-pointer or array typedef`. Use one of three fixes: `c11` mode, a `// -- private` declaration, or a struct around the type.
- **`c11`**. Public declarations keep typedef names, so `void reg(cb f);` stays as written, where `cb` is a function-pointer typedef. The defining file declares the typedef twice, once from the header and once from its own source, which C11 allows and strict C99 doesn't. For strict C99 builds, put a pragma in each defining file before the include:

  ```c
  #define module geom
  #if defined(__clang__)
  #pragma clang diagnostic ignored "-Wtypedef-redefinition"
  #elif defined(__GNUC__)
  #pragma GCC diagnostic ignored "-Wpedantic"
  #endif
  #include "mod.h"
  ```

  [Compilers and flags](#appendix-c11-and-strict-c99) lists which combinations build.
- **`forbid`**. A typedef in a module's source is an error. Structs, unions, and enums still get their typedefs. Use this when a project should have no typedefs of its own.

Redefining a typedef with a different type is an error in every mode, reported by the compiler in the defining file.

## Templates

A template is a type constructor, and it lives inside a module: in the file of module `vec`, `#define template vec, (T: type)` declares the template `vec(T)`. Importing `vec` gives the importing file `vec(int)` and `vec(cstr)`. `vec` alone is not a type. `vec(int)` is a type, with its own functions, and `vec(cstr)` is another. One definition gives you a family of fully typed instances: `vec(int)` and `vec(cstr)` are separate types with their own functions, all generated into `mod.h`.

### Defining one

```c
/* vec.c */
#define module vec
#include "mod.h"
#include <stdlib.h>

// -- private
typedef int T;   /* for the editor only: every instance replaces T */
#define template vec, (T: type)

struct vec(T) { T *items; int len, cap; };

int vec_push(vec(T) *v, T x) {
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

The parameters follow a comma, `vec, (T: type)`, which is the form an editor's preprocessor reads without errors. The template takes the module's name, since only the module's name is imported. A parameter's editor default is a private `#define T int` or a private `typedef int T;`, which names the parameter without a prefix and isn't copied into instances. When the template declares its own type as a struct, union, or enum, the header declares that type for the editor, named by its private defaults (`vec_int` for `#define T int`). A template with no such type, such as a trait, gets only the macro for its name, so `vec(T)` is a type in the template's file without a typedef written by hand. A module has no parameters, so `#define module vec, (T: type)` is an error that points to `template`. A template is also not imported as a module's namespace: see [Using one](#using-one). The `#define T int` line in the private region lets the editor read the file as ordinary C. Every instance replaces it, and the template file itself is never compiled.

### Using one

A file uses a template by calling it, and imports the template to see its instances:

```c
#define module app
#define import (vec)
#include "mod.h"

int app_run(void) {
    vec(int) nums = {0};        /* vec(int) is vec_int */
    vec_int_push(&nums, 3);
    return nums.len;
}
```

Each argument must be one identifier, so give a compound type a name first. The name has to be visible where the template is defined, because instances are written into `mod.h` ahead of the calling file. Put the typedef in a header the template includes, as `example/param` does with `types.h`: `typedef const char *cstr;`, then `vec(cstr)`. A call's name is the template's name with the arguments joined by `_`, so `vec(int)` is `vec_int`, and `vec(cstr)` is `vec_cstr`.

A call without an import is an error, so the import line lists what the file depends on. Importing a template gives you all its instances, and importing one instance by name gives you just that one.

### One name for every instance

With `dispatch=builtin` or `dispatch=c11` in `automod.conf`, the template's operations are also available under their plain names, and each call goes to the instance the argument's type selects:

```c
vec(int) nums = {0};
vec(double) reals = {0};
vec_push(&nums, 3);       /* vec_int_push */
vec_push(&reals, 2.5);    /* vec_double_push */
```

The instance is selected by the first argument whose type is the template's, in any position, as a pointer or by value. A type with no instance is a compile error. `c11` selects with `_Generic`, which needs C11. `builtin` uses GCC and Clang's `__builtin_choose_expr`, and works in C99. An operation with no argument of the template's type gets no plain name, since nothing selects its instance. The plain names are global, so one can hide an unrelated function with the same name.

### Several parameters

`#define template box, (T: type, U: type)` takes two arguments: `box(int, float)` is `box_int_float`. Names that would collide, such as `box(a_b, c)` and `box(a, b_c)`, are an error.

### Higher-kinded parameters

A parameter can be a template, so one module works with any type constructor. In `#define template user, (f: type)`, the body applies the parameter to a type: `f(int)` is the constructor's instance for `int`. `user(option)` then holds `option_int`, and `user(result)` holds `result_int`:

```c
/* user.c */
#define module user
#include "mod.h"
#define template user, (f: type)

struct user(f) { int filled; f(int) value; };
void user_fill(struct user(f) *s, f(int) v) { s->filled = 1; s->value = v; }
f(int) user_get(const struct user(f) *s) { return s->value; }
```

The file that passes a constructor imports it, as `app.c` does with `(option, result, user)`. A declaration that starts with the application, such as `f(int) user_get(...)`, names the function `user_get`. The body only uses the constructor's type: its functions are named per instance (`option_int_some`), so the file that calls them is the one that knows the instance. `tests/cases/hkt` is a working example.

### Names inside a template

Each name the template declares is renamed per instance, so `vec` becomes `vec_int`, and `vec_push` becomes `vec_int_push`. Every name the template declares therefore starts with the template's name, followed by `_` or nothing. [Names](#names) has the full rule.

### Templates that use other templates

A template can import other templates, and a call inside its body instantiates them. If `vec` imports `Into` and calls `Into(T)` in its body, then `vec(int)` also creates `Into_int`. Wherever an instance is visible, the modules its template imports are visible too, since the instance's code needs them. A file that imports only `(vec)` can still use `vec(int)`, even when `vec` imports `(Into)`.

A template can refer to its own instance: inside `pair`, `pair(T)` is the same instance as the one being built.

### Explicit type arguments

A function whose type is the template's parameter is called with that type in its own parentheses. Declare it as `NAME(T)(params)`:

```c
#define module vec
#include "mod.h"
// -- private
typedef int T;
#define template vec, (T: type)
struct vec(T) { T items[8]; int len; };
struct vec(T) vec_new(T)(void) { vec(T) v = {{0}, 0}; return v; }
```

The hub writes a macro for it, `#define vec_new(T) vec_##T##_new`, so the caller spells the type:

```c
vec(int) v = vec_new(int)();      /* vec_int_new() */
```

The explicit list must be the template's parameters, in order, and the name must start with the template's name. A name that doesn't is refused.

A function can also take a type of its own, which the caller names. Declare it as `NAME(U)(params)`, with `U` not one of the template's parameters, and name the owner among the parameters:

```c
option(U) option_map(U)(const option(T) *src, U (*f)(T)) { ... }
```

Each call site names the type, as in `option_map(float)(&a, half)`. The hub makes one copy of the function per instance of the template and per type named, and each copy is a module of its own. The name is the same with or without dispatch. A plain operation works the same way without dispatch: `option_get(int)(&b)` is `option_int_get(&b)`. Without dispatch, the call also names the owner's type arguments first: `option_map(int, float)(&a, half)` is the copy for an `option(int)`, made as `option_int_map_float`. The call names the copy, so it generates it. With `dispatch=builtin` or `c11`, `option_map(float)` takes one argument: it dispatches to the copy for the owner in the first parameter of the template's type, so the owner is chosen from the value.

### Private parts of a template

Types and typedefs in a template are always public, since a file that uses an instance needs them. `// -- private` on a function or variable keeps it out of the API that importers see, but its code still goes in the header, because the instance's other functions may call it. A `#define` in a private region is a helper: it isn't renamed or checked against the template's name, unless its name starts with the template's name.

### Limits

- Parameter names are reserved inside the template. Don't use them for fields or variables.
- Parameters are types only.
- A call inside a disabled `#if` branch still creates its instance.
- Only `automod hub` and `automod lsp` build instances. `gen`, `link`, and `print` refuse templates.

### Templates in modules

A template can be a member of a module, declared in the module's file. The template takes the module's name, since only the module's name is what other files import:

```c
/* vec.c */
#define module vec
#include "mod.h"
// -- private
typedef int T;                       /* the editor's default for T */
#define template vec, (T: type)
struct vec(T) { T items[8]; int len; };
int vec_push(vec(T) *v, T x) { /* ... */ return 1; }
int vec_banner(void) { return 42; }  /* an ordinary member of the module */
```

`vec(int)` is then a type in any file that imports `vec`. Each declaration in the file goes to one of four groups, by the parameters it uses:
- **The template's parameter** (`vec(T)`): copied for each instance, like `vec_push` for `vec(int)`.
- **The function's own type argument** (`box_get(U)` with `box(U)`): a generic member, copied for each explicit argument. It has no owner: `box_get(int)` is `box_get_int`.
- **Both** (`option_map(U)` that uses `option(T)`): copied for each explicit argument and each owner. With `dispatch=builtin` or `c11`, the owner is chosen from the value.
- **Neither**: an ordinary member, compiled once in the module's own file.

Dispatch only changes the group with an owner. A generic member is called the same way with dispatch on or off: `box_get(int)`. A function with an owner takes one argument when dispatch is on, and the owner is chosen from the value: `option_map(float)(&a, half)`. With dispatch off, it takes the owner explicitly: `option_map(int, float)(&a, half)`.

The module's file splits into a module unit and a template unit, and the build compiles the module unit from `.automod/units/`. This works with unity on or off, with fragments on or off, and with `templates=inline` or `templates=source`. The language server shows the template's own file the same way: the editor default, `typedef int T;`, gives the template's own names a type. A parameter's own editor default is a private `typedef` or `#define`, as above.

Remove the template line and the unit goes with it.

## Signatures and functors

A signature states what a module must define. It's declared in a file of its own, which isn't compiled:

```c
/* ordered.c */
#define signature Ordered
typedef struct Ordered_t Ordered_t;
int Ordered_compare(const Ordered_t *a, const Ordered_t *b);
```

A module asserts that it satisfies the signature on its definition line, with a colon:

```c
/* intord.c */
#define module IntOrd: Ordered
typedef int IntOrd_t;
int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x < *y ? -1 : *x > *y; }
```

The hub checks the assertion. The module must define `IntOrd_t` and `IntOrd_compare`, with types that match the signature after its names are mapped. Parameter names don't matter. A mismatch is reported on the assertion line, with the two declarations. The [editor](editor.md#what-the-editor-shows) shows the same error.

A signature isn't imported. `#define import (Ordered)` is an error.

### Functors

A functor is a parametric module: `#define module Set, (O: Ordered)` takes modules. A parameter whose kind is a signature accepts any module that satisfies it. The keyword follows the parameters: `template` takes type parameters, `module` takes signature parameters, and one list can't mix them:

```c
/* set.c */
#define module Set, (O: Ordered): SetS
#include "mod.h"
#include <stdlib.h>

struct Set_node { struct Set_node *next; O_t key; };
typedef struct Set_node *Set_t;
typedef O_t Set_elem;

int Set_insert(Set_t *s, Set_elem x) {
    Set_t *p = s;
    while (*p && O_compare(&(*p)->key, &x) < 0)
        p = &(*p)->next;
    if (*p && O_compare(&(*p)->key, &x) == 0)
        return 0;
    {
        Set_t n = malloc(sizeof *n);
        if (!n)
            return 0;
        n->key = x;
        n->next = *p;
        *p = n;
    }
    return 1;
}
```

The body names its argument's types and functions as `O_t` and `O_compare`. A call supplies the module, and the functor's names take the module's name:

```c
/* app.c */
#define module app
#define import (Set, IntOrd)
#define IntSet Set(IntOrd)
#include "mod.h"

int app_count(void) {
    IntSet_t s = 0;
    IntSet_insert(&s, 3);
    IntSet_insert(&s, 1);
    IntSet_insert(&s, 3);
    return IntSet_size(&s);       /* 2 */
}
```

`#define IntSet Set(IntOrd)` names the instance, so its symbols are `IntSet_insert` and `IntSet_t`. Without a name, `Set(IntOrd)` is `Set_IntOrd`. Two names for one call give two separate instances, and a name can't be used for two different calls. The name is also a macro, so a bare `IntSet` in code means `Set(IntOrd)`.

The name can be defined above or below `#include "mod.h"`, and an export can name an instance defined below it. The usual order is the module line, the imports, the instances, the export, then the include, so each line refers to what is already defined.

The call checks its argument. `Set(Other)` reports which function is missing, at the call. The instance imports its arguments, so a file that imports only `(Set)` still sees `IntOrd`. The file that calls a functor imports it: `#define import (Set)`.

A functor can take several modules, `#define module Table, (K: Ordered, V: Showable)`, applied as `Table(IntOrd, Name)`. Each argument is checked against its own signature, and each parameter is replaced by its own argument. A file can export an instance it applies itself: with `#define export (IntSet)` and `#define IntSet Set(IntOrd)`, importers of the file see `IntSet_insert` and `IntSet_t`, and the file doesn't import `IntSet`. The export is refused if the name is an instance some other file applied, or a name the file doesn't define.

A functor can also assert a result signature, `#define module Set, (O: Ordered): SetS`. The hub checks the functor's own body against `SetS`, and checks every instance too. Its own file sees the parameter names declared, so the editor reads the body without placeholders.

Several signatures can be asserted, as in `#define module foo: A, B`.

### Limits

- `type` is reserved. It's the kind of a type parameter, so a signature can't be named `type`.
- A module that asserts a signature can't include `mod.h`. The assertion line reads as a C macro call, so the header's gates fail to compile. Such a module declares what it uses. Parametric modules (templates and functors) can include `mod.h`, and so can any module that doesn't assert a signature.

## Names

Every name in a program is a C name, so names have to be unique, and some are renamed. This table has the rules, and the sections above have the details.

| Name | Rule | Example | Checked |
|---|---|---|---|
| Declaration in a plain module | Any name. Keep it unique across the project; a module prefix is the usual convention | `geom_dist2` | No. A clash shows up at link time |
| `static` function in a plain module | Private to its file | `static int helper` | — |
| Template's functions, types, and `static`s | Start with the template's name, then `_` or nothing | `vec`, `vec_push` | Yes |
| Helper macro in a private region | Exempt | `#define For vec(T)` | — |
| Signature's names | The signature's name, then `_` | `Ordered_t`, `Ordered_compare` | Yes |
| Module satisfying a signature | The module's name, then the same suffix | `IntOrd_t`, `IntOrd_compare` | Yes |

A plain module's name isn't a prefix requirement, and two plain modules that both declare a non-`static` `dist2` aren't caught by automod. The linker reports `multiple definition`. 

## Macros and preprocessing

A `#define` in a module's file reaches its importers, under the same `#if`. Three things don't: `module`, `import`, and `fileid`; macros in a private region; and macros the file later `#undef`s.

Macros are expanded by a built-in preprocessor (`--cpp=local`), which reads your project's headers. It doesn't read system headers, so a macro from one, such as `INT_MAX` in an array size, is unknown to it. For those, use `--cpp=cc`, which runs the system preprocessor once. See [config.md](config.md#the-preprocessor).

## Appendix: c11 and strict C99

With `typedefs=c11`, a defining file declares its typedef twice. Which combinations build:

| Compiler | Flags | Result |
|---|---|---|
| gcc | `-std=c99` | builds, no warning |
| gcc | `-std=c99 -Wall -Wextra -Werror` | builds |
| gcc | `-std=c99 -Wpedantic` | warning |
| gcc | `-std=c99 -Wpedantic -Werror` | error |
| clang | `-std=c99` | warning: redefinition is a C11 feature |
| clang | `-std=c99 -Wall -Wextra -Werror` | error |
| clang | `-std=c99 -Wall -Wextra -Werror -Wno-typedef-redefinition` | builds |
| gcc or clang | `-std=c11 -Wpedantic -Werror` | builds |

The pragmas in [c11 mode](#typedef-modes) make the strict C99 builds pass. Both compile under `-std=gnu99 -Wpedantic -Werror` too.
