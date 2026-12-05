# Language guide

This covers what goes in a module's files: what other files see, how types are shared, generic code, and signatures and functors. Building is in [build.md](build.md), settings and commands are in [config.md](config.md), and the editor is in [editor.md](editor.md).

## Modules

A module is a set of files that share a name. Each file says which module it belongs to, which modules it uses, and includes the generated header:

```c
#define module math
#define import (vec)
#include "mod.h"

int math_f(void) { return math_g() + 1; }  /* math_g is in math_b.c: same module, no import */
```

There are no prototypes to write. `mod.h` declares every function of every module, so any file of a module can call any function of that module, in another file or further down the same one.

### What importers see

An import brings in the imported module's declarations: its functions, types, macros, and generic code. A file sees only the modules it imports. If `app` imports `vec`, it sees `vec`'s declarations and nothing that `vec` imports.

A file can import up to 32 modules by name. `package(NAME)` stands for a whole vendored package and doesn't count toward the limit; see [vendor.md](vendor.md#importing-a-whole-package).

Put `// -- private` above a declaration to keep it inside its module:

```c
// -- private
int cache_slot(int key) { return key & 15; }
```

`// -- private begin` and `// -- private end` mark a whole region.

### Re-exporting

`#define export (geom)` passes an import on. A file that imports the module also sees the modules it exports:

```c
#define module shapes
#define import (geom, stats)
#define export (geom)
#include "mod.h"
```

A file that imports `shapes` sees `geom`, but not `stats`. A module can export only what it imports, or a functor instance it applies itself (see [Functors](#functors)). Exports chain: if `top` imports `shapes`, `top` sees `geom` too.

### Submodules

A submodule is an ordinary module whose name starts with its parent's: `geom_pt` is imported as `#define import (geom_pt)`. It has no special access to `geom`, and importing `geom` doesn't bring it in. `geom::pt` is refused.

## Types

### Structs, unions, and enums

Each `struct`, `union`, and `enum` gets a typedef of its own name, so after `struct Vec2 { int x, y; };`, `Vec2` is a type in every file that sees the module. Don't write those typedefs yourself: in the default mode, `typedef struct X {...} X;` and `typedef struct X X;` are errors. Other typedefs, such as scalar, function-pointer, and array typedefs, are yours to write.

Importers get the full definitions, so they can use the types by value.

### Using types across files of one module

Files of one module can use each other's types through pointers. To use a type by value in another file of its module, give the defining file a unique id before the include:

```c
#define fileid geom_pt_c
#include "mod.h"
```

### Typedef modes

`typedefs=` in `automod.conf` picks how your own typedefs reach the header. The default, `expand`, is strict C99.

- **`expand`** (default). A scalar typedef is replaced by its underlying type in public declarations: `u32 get(void)` is declared as `unsigned int get(void);`, and importers get `typedef unsigned int u32;` too. A function-pointer or array typedef can't be replaced, so a public declaration that uses one stops the hub. Make the declaration private, wrap the type in a struct, or use `c11` mode.
- **`c11`**. Public declarations keep typedef names as written. The defining file then sees each typedef twice, once from the header and once in its own source, which C11 allows and strict C99 doesn't. For a strict C99 build, silence that in each defining file:

  ```c
  #define module geom
  #if defined(__clang__)
  #pragma clang diagnostic ignored "-Wtypedef-redefinition"
  #elif defined(__GNUC__)
  #pragma GCC diagnostic ignored "-Wpedantic"
  #endif
  #include "mod.h"
  ```

  [The appendix](#appendix-c11-and-strict-c99) lists which compiler and flag combinations build.
- **`forbid`**. A typedef in a module's source is an error. Structs, unions, and enums still get theirs.

## Generics

automod adds two kinds of generic code to C: generic functions, `T max_of(T)(T a, T b)`, and generic types, `struct vec(T) {...}`. Each set of type arguments the program uses makes one instance: a plain C function or type named by the generic's name and its arguments, so `max_of(int)` is `max_of_int` and `vec(double)` is `vec_double`. Only the instances the program uses are made, and the compiler checks each one as ordinary C.

Generics aren't tied to modules. A generic function or type is a declaration like any other: write it in any module, give it any name, and every file that sees that module can use it, as it would use the module's functions. One module can hold any number of generics alongside ordinary code.

### Generic functions

A function's type parameters go in parentheses after its name:

```c
/* num.c */
#define module num
#include "mod.h"
// -- private
typedef int T;   /* for the editor: see "Generic code in the editor" */
// -- private
typedef int A;
// -- private
typedef int B;

T max_of(T)(T a, T b) { return a > b ? a : b; }
A first(A, B)(A a, B b) { (void)b; return a; }
T max3(T)(T a, T b, T c) { return max_of(T)(max_of(T)(a, b), c); }
```

A call names the types the same way, before its arguments:

```c
max_of(int)(3, 4);              /* max_of_int, returns int */
max_of(double)(2.5, 1.0);       /* max_of_double, returns double */
first(char, double)('q', 1.0);  /* first_char_double */
```

Each function has its own parameters, and each is made on its own: `max_of(int)` makes `max_of_int` and nothing else. A function that only compiles for some types, such as `int len_of(S)(const S *s) { return s->len; }`, works for every type a call actually uses. A body can call other generic functions with its own parameters, as `max3` does, and those instances are made too. A type parameter doesn't have to appear in the function's parameters: `unsigned long width(T)(void) { return sizeof(T); }` is called as `width(int)()`.

A generic function can be `static`, private, or declared before it's defined, like any other function. A private one can be called only from its own module.

### Generic types

A struct, union, or enum whose name is followed by its parameters is a generic type:

```c
/* vec.c */
#define module vec
#include "mod.h"
#include <stdlib.h>

// -- private
typedef int T;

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

```c
vec(int) nums = {0};        /* struct vec_int */
vec_push(int)(&nums, 3);    /* vec_push_int */
```

These heads declare a generic type:

- `struct vec(T) {...}`, `union vec(T) {...}`, or `enum vec(T) {...}`;
- `typedef struct vec(T) {...} vec(T);`;
- `typedef const T *cref(T);`, a typedef of a type that uses its parameters.

`vec` alone isn't a type; `vec(int)` and `vec(double)` are two separate types. A file can declare several generic types, and none of them needs the module's name.

### Functions of a generic type

A generic function that uses a generic type with its parameters, as `vec_push(T)` uses `vec(T)`, belongs to that type: each instance of the type comes with its own copy, so `vec(int)` brings `vec_push_int`. So does a function that uses another type the generic type's file declares, or one of the type's parameters without listing it. Any other generic function stands on its own, whatever its parameter is called: in `vec.c`, `T twice(T)(T x)` is made only for the types `twice` is called with.

A function of a type can take type parameters of its own after the type's. `option_map` maps an `option(T)` to an `option(U)`, so it lists `T` first, then its own `U`:

```c
option(U) option_map(T, U)(const option(T) *src, U (*f)(T)) { ... }

option(float) c = option_map(int, float)(&a, half);   /* option_map_int_float */
```

The list names every type parameter the function's head uses, the type's first, in order. A type parameter of its own must appear in the head.

### Using generic code

A file uses generics through the module that declares them: `#define import (vec)` gives the file `vec(T)`, its functions, and every other generic `vec` declares. A call without that import is an error at the call. `#define import (vec_int)` imports one instance only.

Each type argument is one identifier, so name a compound type first: `typedef const char *cstr;`, then `vec(cstr)`. The name must be visible where the generic is declared, since the instance is written into `mod.h`: put the typedef in a header the generic's file includes, as [`tests/cases/param`](../tests/cases/param/) does with `types.h`.

Generic types can take several parameters, `struct box(T, U)`, used as `box(int, float)`, which is `box_int_float`. Arguments whose joined names would collide, such as `box(a_b, c)` and `box(a, b_c)`, are an error.

### Dispatch symbols

With `dispatch=c11` or `dispatch=builtin`, each generic function also gets a dispatch symbol, its name followed by `_`, that picks the instance from the argument types, so a call doesn't spell them:

```c
vec_push_(&nums, 3);        /* vec_push_int */
vec_push_(&reals, 2.5);     /* vec_push_double */
max_of_(3, 4);              /* max_of_int */
option_map_(&a, half);      /* option_map_int_float: U is half's return type */
```

A function of a generic type picks the instance from the arguments of that type. A value of a parameter type, like the `T x` of `vec_push`, then converts as in any call. Where nothing else names the type, the values do, so `option_some_(21)` is `option_some_int`. Arguments that name two different instances, or a type the function doesn't take, are an error.

Types that no argument gives are written first: `result_ok_(parse_err_t)(7)` takes `T` from `7` and is told `E`, and `option_none_(int)()` takes everything from its list. The call's result has the instance's type, so `auto v = vec_from_(xs, 4)` is a `vec(int)`. A dispatch call also makes the instance it needs, even when nothing else names it.

`c11` uses `_Generic`. `builtin` uses GCC and Clang's `__builtin_choose_expr` and works in C99. With `monomorphize=on`, the default, the hub also writes a build of copies in which every dispatch call is a direct call to its instance, which needs neither (see [The monomorphized build](build.md#the-monomorphized-build)). The explicit form, `vec_push(int)(...)`, works in every mode.

### Generic code that uses generic code

A generic body can use other generics, and each instance makes the instances its body needs. If `vec`'s file imports `Into` and calls `Into(T)` in a body, `vec(int)` makes `Into_int` too. A file that can see an instance can also see the modules its generic imports, so a file that imports only `(vec)` can still use `vec(int)`.

A parameter can itself be a generic type, so one generic works with any type constructor. In `struct user(f) { int filled; f(int) value; };`, `user(option)` holds an `option(int)` and `user(result)` a `result(int)`. [`tests/cases/hkt`](../tests/cases/hkt/) is a working example.

### Mixing generic and ordinary code

A file can hold generic and ordinary code side by side. An ordinary function is compiled once, as usual, and can use the generics with concrete types:

```c
int vec_total(void) {
    vec(int) v = {{0}, 0};
    vec_push(int)(&v, 2);
    return v.len + twice(int)(5);
}
```

That works in the generic code's own file and in the module's other files, in any order, with no import. A generic type can hold the module's own types by value, as `struct option(T) { enum option_tag tag; T some; };` holds an enum declared in the same file. Files with generic code are compiled from a generated copy; the build files take care of that (see [build.md](build.md#generated-sources)).

### Generic code in the editor

The editor reads each file on its own, before any instance exists, so give each type parameter a placeholder in a private region: `typedef int T;` or `#define T int`. The placeholder is only for the editor, and no instance includes it.

In the file that declares them, `vec(T)` and `max_of(T)` are the file's own placeholders, `vec_T` and `max_of_T`, while `vec(int)` and `max_of(double)` are the real instances, so static assertions about them hold in the editor too. The module's other files read the declaring file's types by value when it has a [`fileid`](#using-types-across-files-of-one-module).

### Includes

A file's `#include` lines at its top, before its first declaration or macro, are its dependencies, and they stay outside the module system: they're never copied into generic code. The header reads each of them once per translation unit, wherever the module or any of its instances is visible, so the files that use a generic read its headers once, with or without an include guard, however many instances they see.

An `#include` further down, after the macros that configure it, as a trait's header is, is part of the code around it: each instance of the generic code reads it again, for its own types.

### Generic macros

A generic that is only a macro, such as a trait in c-trait, is declared with `#define template Into, (T: type)` in the module `Into`. It declares the macro `Into(T)` and no type.

### Rules

- A generic's names are its own: a generic function or type can have any name, and an instance adds its arguments to that name. Other types a generic type's file declares for it, such as `vec_node`, start with the type's name.
- Type parameters are types only, and their names are reserved inside the generic code: don't use them for fields or variables.
- A function that uses two of its file's generic types with their parameters is refused, since it would belong to both. Split it.
- `// -- private` on a function of a generic type keeps it out of the declarations importers see, but its code still comes with each instance. The generic type and its other types are always public, since users of an instance need them.
- A call inside a disabled `#if` branch still makes its instance.
- Only `automod hub` and `automod lsp` make instances. `gen`, `link`, and `print` refuse generic code.

## Signatures and functors

A signature states what a module must define. It's a file of its own, which isn't compiled into the program. It includes `mod.h`, so it's C on its own: the editor reads it, and `cc -fsyntax-only ordered.c` checks it:

```c
/* ordered.c */
#define signature Ordered
#include "mod.h"
typedef struct t t;
int compare(const t *a, const t *b);
```

A signature's names need no prefix. A module that asserts it provides them under its own name, so these become `IntOrd_t` and `IntOrd_compare`.

A module asserts a signature on its module line, after a colon:

```c
/* intord.c */
#define module IntOrd: Ordered
typedef int IntOrd_t;
int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x < *y ? -1 : *x > *y; }
```

The hub checks that `IntOrd` defines `IntOrd_t` and `IntOrd_compare` with types that match the signature. Parameter names don't matter. A mismatch is reported on the assertion line, with both declarations, and the [editor](editor.md#what-the-editor-shows) shows it there too. A module can assert several signatures: `#define module foo: A, B`.

A signature can require a generic type: `typedef struct Container_box(T) Container_box(T);` in `Container` asks every module asserting it to declare a generic type with one parameter, named with the module's prefix: `vec_box(T)`. The hub checks the number of parameters and the keyword (a struct for a struct), not the parameter names.

A signature isn't imported: `#define import (Ordered)` is an error.

### Functors

A functor is a module that takes modules: `#define module Set, (O: Ordered)`. Each parameter accepts any module that satisfies its signature:

```c
/* set.c */
#define module Set, (O: Ordered): SetS
#include "mod.h"
#include <stdlib.h>

struct node { struct node *next; O_t key; };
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
    for (t p = *s; p; p = p->next)
        n++;
    return n;
}
```

The body uses its argument as `O_t` and `O_compare`, and its own names need no prefix. A file applies the functor and names the result:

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

`#define IntSet Set(IntOrd)` names the instance, so its names are `IntSet_insert` and `IntSet_t`. Without a name, `Set(IntOrd)` is `Set_IntOrd`. Two names for one application give two separate instances. The name is also a macro, so a bare `IntSet` means `Set(IntOrd)`.

The application is checked against the signature: `Set(Other)` reports what `Other` is missing, on its line. The instance imports its arguments, so a file that imports only `(Set)` still sees `IntOrd`.

A functor can take several modules, `#define module Table, (K: Ordered, V: Showable)`, applied as `Table(IntOrd, Name)`. It can also assert a result signature, as `Set` asserts `SetS` above, and the hub checks its body and every instance against it. A file can export an instance it applies: with `#define IntSet Set(IntOrd)` and `#define export (IntSet)`, the file's importers see `IntSet_insert`.

### Limits

- `type` is reserved, so a signature can't be named `type`.
- A module that asserts a signature can't include `mod.h`, since the header can't read a module line with a colon, so it declares what it uses itself. A signature file, a functor, and any other module can include `mod.h`.

## Names

Every name ends up a C name, so names must be unique.

| Name | Rule | Example |
|---|---|---|
| Declaration in a module | Any name. Keep it unique across the project; the module's name as a prefix is the usual convention. A clash is reported by the linker. | `geom_dist2` |
| Generic function | Any name; an instance adds its arguments | `max_of`, instance `max_of_int` |
| Generic type | Any name; an instance adds its arguments | `vec`, instance `vec_int` |
| Other type declared with a generic type | Starts with the generic type's name | `vec_node`, instance `vec_node_int` |
| Signature's names | No prefix; a module asserting the signature provides them with its own | `t`, `compare`; `IntOrd_t`, `IntOrd_compare` |
| Functor's own names | No prefix; each instance adds its name | `insert`; `IntSet_insert` |

### Unprefixed names

With `#define unprefixed` in a module's files, the module writes its names without the prefix, and every other file sees them with it: `push` in module `vec` is `vec_push` to importers.

```c
/* vec.c */
#define module vec
#define unprefixed
#include "mod.h"
struct t { int items[8]; int len; };
int push(struct t *v, int x) { return v->len++, x; }   /* vec_push to importers */

/* app.c */
#define module app
#define import (vec)
#include "mod.h"
int app_run(void) { vec_t a = {{0}, 0}; return vec_push(&a, 1); }
```

The module's main type is `t`, which importers see as `vec_t`. Generic code is renamed the same way: `push(T)` is `vec_push(T)`. Static names and `main` keep their names, and errors point at the lines you wrote.

This is a prototype, with these limits:

- Macros and enum constants keep their names, so a macro that uses a renamed name must spell it with the prefix.
- A declaration named like the module itself, such as `struct vec`, is refused; name it `t`.
- A declared name that is also used as a member name in the same file (`p->push`) is refused, and so is a file that already uses the prefixed name (`vec_push`) for something else.
- The editor shows the names as you wrote them.

## Macros and preprocessing

A `#define` in a module's file reaches its importers, under the same `#if`, except `module`, `import`, `export`, and `fileid`, macros in a private region, and macros the file later `#undef`s.

automod reads macros with its own preprocessor, which reads your project's headers but not the system's. A system macro the hub needs to understand, such as `INT_MAX` in an array size, needs `--cpp=cc`; see [config.md](config.md#the-preprocessor).

## GNU and C23 forms in C99

You can write `auto`, `typeof`, and GNU statement expressions, and the build compiles plain C99: the hub writes each form out in the copy it compiles, and your source keeps what you wrote. `canonicalize=` in [config.md](config.md) turns each lowering off.

### Type inference

`auto x = e;` (C23) and `__auto_type x = e;` declare `x` with the type of `e`. The build sees the type written in: `struct pt a = mk(n);`. An `auto` next to another type word, as in `auto int k = 2;` or `auto *p = q;`, is the storage class, as in C99.

`typeof(x)`, `__typeof__(x)`, `typeof_unqual(x)`, and `__typeof_unqual__(x)` work wherever a type does: declarations, casts, `sizeof`, and file scope. `typeof` keeps qualifiers, and the `_unqual` forms drop them.

Both work in generic code, typed for each instance. A type with no C name (an anonymous struct, an array, a function) and an expression the hub can't type stop the build, with the file and line.

### Statement expressions

A statement expression, `({ ... })`, is lowered wherever its value can be moved out of the expression without changing what runs:

- as a statement, an initializer, or a `return` value;
- as an operand, an argument, or the right side of an assignment, where its block runs first, as GCC and Clang run it;
- as the right side of `&&` or `||`, or a branch of `?:`, where it runs only when the condition selects it, if the condition has no side effects;
- in the condition of an `if`, `while`, `for`, or `do`, where it runs each time the condition is evaluated;
- inside a macro, which is expanded where the module uses it, and inside another statement expression or in generic code.

Where it can't be moved safely, such as after a top-level comma in the same statement, it's left as written, and the file then needs a GNU mode (`-std=gnu11`).

## Appendix: c11 and strict C99

With `typedefs=c11`, a defining file declares its typedefs twice. Which combinations build:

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

The pragmas in [c11 mode](#typedef-modes) make the strict C99 builds pass. Both also compile under `-std=gnu99 -Wpedantic -Werror`.
