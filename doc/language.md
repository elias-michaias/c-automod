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

### Submodules

A submodule is an ordinary module whose name carries its parent's: `geom_pt` is the submodule `pt` of `geom`, and it's imported like any other module, `#define import (geom_pt)`. The hub gives it no special relation to `geom`, so it doesn't see `geom`'s declarations unless it imports `geom` too, and importing `geom` doesn't bring `geom_pt`. A `::` in an import list is refused, so `geom::pt` is an error.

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

A template is a type constructor, and it lives inside a module: in the file of module `vec`, the declaration `struct vec(T) {...}` declares the template `vec(T)`. The parameters come from the declaration. Importing `vec` gives the importing file `vec(int)` and `vec(cstr)`. `vec` alone is not a type. `vec(int)` is a type, with its own functions, and `vec(cstr)` is another. One definition gives you a family of fully typed instances: `vec(int)` and `vec(cstr)` are separate types with their own functions, all generated into `mod.h`.

### Defining one

```c
/* vec.c */
#define module vec
#include "mod.h"
#include <stdlib.h>

// -- private
typedef int T;   /* for the editor only: every instance replaces T */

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

A parameterized head is a template when its name is the module's own. These declare the template `vec(T)`, and the parameters are the names in the head's parentheses:

- `struct vec(T) {...}`, `union vec(T) {...}`, or `enum vec(T) {...}`;
- `typedef struct vec(T) {...} vec(T);`, the typedef of the template's own struct, which repeats the typedef each instance gets;
- `typedef const T *vec(T);`, a typedef of a type that uses the parameters.

A name in the parentheses is a parameter when the declaration's type uses it, as the `T` of `typedef const T *vec(T);` is. A head with another name declares its own template in the same module, as `union box(T)` does in a file named `other`. A module can declare several templates, each from its own declaration, and each one's name can differ from the module's. Each declaration goes to the template it names: one whose name the declaration mentions, or whose name is the prefix of the declaration's own name, so `pair_sum(T)` is `pair`'s. A declaration that names two templates is an error, and so is one that uses a template's parameter but names none.

Importing a module imports all of its templates, as it imports its other symbols: a template comes with its module, so `#define import (shapes)` gives the file `option(int)`, `pair(int)`, and any other template `shapes` declares.

A generic function that belongs to none of the module's templates is a template of its own: see [Generic functions](#generic-functions). A template with a type comes from its head. A template with no type of its own, such as a trait's macro, is declared with the template directive: `#define template Into, (T: type)` in the module `Into`. It declares the macro `Into(T)` and no type, so the module can't also have a head of that name.

A function that uses a parameter in its head names it in its own parentheses, `vec_push(T)(...)`, as [Explicit type arguments](#explicit-type-arguments) describes. A template comes with its module, so importing the module imports it. A parameter's editor default is a private `#define T int` or a private `typedef int T;`, which names the parameter without a prefix and isn't copied into instances. When the template declares its own type as a struct, union, or enum, the header declares that type for the editor, named by its parameters: in the template's own file, `vec(T)` is `vec_T` and `vec_push(T)` is `vec_push_T`, whatever `T`'s default is, so a concrete `vec(int)` or `vec_push(double)` there names the real instance, which the editor sees declared when the module uses it. A template with no such type, such as a trait, gets only the macro for its name, so `vec(T)` is a type in the template's file without a typedef written by hand. `#define module vec, (T: type)` is an error: the head declares a template's parameters. A functor's parameters are signatures, as `#define module Set, (O: Ordered)` shows. A template is also not imported as a module's namespace: see [Using one](#using-one). The `#define T int` line in the private region lets the editor read the file as ordinary C. Every instance replaces it, and the template file itself is never compiled.

### Using one

A file uses a template by calling it, and imports the template to see its instances:

```c
#define module app
#define import (vec)
#include "mod.h"

int app_run(void) {
    vec(int) nums = {0};        /* vec(int) is vec_int */
    vec_push(int)(&nums, 3);    /* vec_push_int */
    return nums.len;
}
```

Each argument must be one identifier, so give a compound type a name first. The name has to be visible where the template is defined, because instances are written into `mod.h` ahead of the calling file. Put the typedef in a header the template includes, as `example/param` does with `types.h`: `typedef const char *cstr;`, then `vec(cstr)`. A call's name is the template's name with the arguments joined by `_`, so `vec(int)` is `vec_int`, and `vec(cstr)` is `vec_cstr`.

A call without an import is an error, so the import line lists what the file depends on. Importing a template gives you all its instances, and importing one instance by name gives you just that one.

### Calls name their types

A call of a template's function names the types it's for, in its own parentheses before the arguments:

```c
vec(int) nums = {0};
vec(double) reals = {0};
vec_push(int)(&nums, 3);        /* vec_push_int */
vec_push(double)(&reals, 2.5);  /* vec_push_double */
```

The name is a macro: `vec_push(T)` expands to `vec_##T##_push`, so the call picks the instance from the type it names. There is no plain-name form: `vec_push(&nums, 3)` is refused by the compiler. The `dispatch` setting doesn't change these calls, see [Dispatch symbols](#dispatch-symbols) for the calls that choose the instance from the arguments.

### Dispatch symbols

With `dispatch=c11` or `dispatch=builtin` in `automod.conf`, a template's function that takes its type through a parameter also gets a dispatch symbol, its name with `_` at the end:

```c
vec(int) nums = {0};
vec(double) reals = {0};
vec_push_(&nums, 3);        /* vec_push_int */
vec_push_(&reals, 2.5);     /* vec_push_double */
```

The symbol picks the instance from the arguments whose type is the template's, as a pointer (`struct vec(T) *`) or by value (`struct vec(T)`). It checks them in argument order: the first selects the instance, and each later one must be that instance too. A call that mixes two instances, or passes some other type where the template's is expected, is a compile error. A parameter of the template's type by value, such as the `T x` of `vec_push`, chooses nothing, since the pointer already names the instance, so a literal converts as it does for any call. Where no other argument names the type, as in `option_some(T)(T v)`, the value does choose: `option_some_(21)` is `option_int_some`. `c11` selects with `_Generic`, which needs C11. `builtin` uses GCC and Clang's `__builtin_choose_expr`, and works in C99.

A dispatch call's result has the return type of the instance it selects, so `__auto_type v = vec_from_(xs, 4)` is a `vec(int)`, and a value from one call can be the argument of the next. A dispatch call also makes the instance it needs. `stats_first_or_(&v, -1)` with a `struct vec(int)` argument makes `stats(int)` when nothing else named it: the types pass reads the argument types, and generates the instance they name. A template's body does the same: its dispatch calls make the instances they need, and an instance that a body needs can need another. The hub declares each requested instance before the code that calls it is typed, and repeats that pass until it asks for nothing new.

Type inference is written in the source and built as C99. `auto x = e;` (C23) and `__auto_type x = e;` declare `x` with the type of `e`. The source keeps the keyword; the build's unit (or a template instance's file) has the type written in, so the compiler sees a plain declaration: `struct pt a = mk(n);`, `const long c = 3L;`. An `auto` is a type when no other type word is in the declaration and its name has an initializer: `auto int k = 2;` and `auto *p = q;` keep `auto` as the storage class.

The types come from the analyzer, which reads each declaration in the environment the build reads it in. A dispatch call's type is the instance it selects, so `auto s = vec_sum_(&v);` takes the sum's type. A template's body is typed for each instance, with the instance's own arguments: each instance's source is rewritten, so the header and any generated files have the types too. Nothing is forced: a template with an `auto` keeps its inline or `templates=source` form, and the system preprocessor is not required. A monomorphized build types its copies the same way. A type with no C name (an anonymous struct, a function, an array), a declaration with no initializer, and a declaration the analyzer can't type all stop the build, with the file and line.

`typeof(x)`, `__typeof__(x)`, `typeof_unqual(x)`, and `__typeof_unqual__(x)` take the type of their operand before any conversion, so a variable keeps its qualifiers, and the unqualified forms drop them. The operand is a type name or an expression, and it works where a type does: a declaration (`typeof(a) b = a;`), a cast, a `sizeof`, and a file-scope declaration. Like `auto`, the build's unit has the type written in, so `typeof(a) b = a;` is `struct pt b = a;` there and the source keeps the operator. The same holds in a template's body, for each instance, and in the monomorphized build. An array or function type has no C name here, and is refused.

A function with its own type argument, such as `option_map(T, U)`, gets one too. Its copy depends on that argument, which the hub reads from the call: `option_map_(&a, half)` takes `U` from `half`'s return type, so the call needs no type named. The hub reads the argument types with its type analyzer, in a first pass over the project (see [The types pass](internals.md#the-types-pass)). The own type must be one identifier, such as `float`, so its copy can be named, and a call whose arguments match no instance is a hub error, at the call's line. The explicit call, `option_map(int, float)`, works in every mode.

A type no argument names is written first, in the call's explicit list, and the symbol takes the rest from the arguments. `result(T, E)`'s `ok` takes `T` from its value, but nothing gives `E`, so the call is `result_ok_(parse_err_t)(7)`. `result_err_(int)(e)` names `T` first and takes `E` from `e`. A function with no argument at all takes its whole list: `option_none_(int)()`. The explicit list holds only the types the arguments don't name, in the order of the head, so `result_from_option_(&o, e)` needs no list when the option and the error name both types.

### Several parameters

`struct box(T, U)` takes two arguments: `box(int, float)` is `box_int_float`. Names that would collide, such as `box(a_b, c)` and `box(a, b_c)`, are an error.

### Higher-kinded parameters

A parameter can be a template, so one module works with any type constructor. In `struct user(f)`, the body applies the parameter to a type: `f(int)` is the constructor's instance for `int`. `user(option)` then holds `option_int`, and `user(result)` holds `result_int`:

```c
/* user.c */
#define module user
#include "mod.h"

struct user(f) { int filled; f(int) value; };
void user_fill(f)(struct user(f) *s, f(int) v) { s->filled = 1; s->value = v; }
f(int) user_get(f)(const struct user(f) *s) { return s->value; }
```

The file that passes a constructor imports it, as `app.c` does with `(option, result, user)`. Each function's head uses the parameter `f`, so it lists it: `user_get(f)(...)` is the function `user_get`, with the constructor as its type argument. The body only uses the constructor's type: its functions are named per instance (`option_some_int`), so the file that calls them is the one that knows the instance. `tests/cases/hkt` is a working example.

### Names inside a template

A template's type is renamed per instance: `vec` becomes `vec_int`. A function keeps its own name and takes the instance's arguments after it: `vec_push` becomes `vec_push_int`. So a function's name can be anything, and it doesn't need the name of any type. [Names](#names) has the full rule.

### Templates that use other templates

A template can import other templates, and a call inside its body instantiates them. If `vec` imports `Into` and calls `Into(T)` in its body, then `vec(int)` also creates `Into_int`. Wherever an instance is visible, the modules its template imports are visible too, since the instance's code needs them. A file that imports only `(vec)` can still use `vec(int)`, even when `vec` imports `(Into)`.

A template can refer to its own instance: inside `pair`, `pair(T)` is the same instance as the one being built.

### Explicit type arguments

A function whose head uses one of the template's parameters names the parameters in its own parentheses, before its arguments: `NAME(T)(params)`. The list names every parameter the head uses, in the template's order. A function's own type arguments come after them, so `NAME(T, U)(params)` has the owner `T` and the function's own `U`:

```c
#define module vec
#include "mod.h"
// -- private
typedef int T;
struct vec(T) { T items[8]; int len; };
struct vec(T) vec_new(T)(void) { vec(T) v = {{0}, 0}; return v; }
int vec_push(T)(vec(T) *v, T x) { /* ... */ return 1; }
```

The hub writes a macro for each name, `#define vec_new(T) vec_##T##_new`, so the caller spells the types:

```c
vec(int) v = vec_new(int)();      /* vec_new_int() */
vec_push(int)(&v, 3);             /* vec_push_int */
```

A function's own type argument is written the same way. `option_map(T, U)` takes the owner's type first and its own second, so `option_map(int, float)` is the copy for an `option(int)` with `float`, made as `option_map_int_float`:

```c
option(U) option_map(T, U)(const option(T) *src, U (*f)(T)) { ... }
option(float) c = option_map(int, float)(&a, half);
```

The rules, checked when the template is read:
- A head that uses a parameter needs the list, and the list names every parameter the head uses.
- An own type argument in the list must appear in the head: `box_get(U)(int x)` is refused, since `U` is not used.
- The template's parameters come first in the list, in their order, then the function's own type arguments.
- A head that uses no template type needs no list. With its own type argument named, as in `box_get(U)(U *p)`, a call names it: `box_get(int)`.
- A type's name must start with the template's name. A function's name is free: its instance adds the arguments after it.

### Private parts of a template

Types and typedefs in a template are always public, since a file that uses an instance needs them. `// -- private` on a function or variable keeps it out of the API that importers see, but its code still goes in the header, because the instance's other functions may call it. A `#define` in a private region is a helper: it isn't renamed or checked against the template's name, unless its name starts with the template's name.

### Limits

- Parameter names are reserved inside the template. Don't use them for fields or variables.
- Parameters are types only.
- A call inside a disabled `#if` branch still creates its instance.
- Only `automod hub` and `automod lsp` build instances. `gen`, `link`, and `print` refuse templates.

### Templates in modules

A template can be a member of a module, declared in the module's file. Importing the module imports the template, so other files see it through the module's name:

```c
/* vec.c */
#define module vec
#include "mod.h"
// -- private
typedef int T;                       /* the editor's default for T */
struct vec(T) { T items[8]; int len; };
int vec_push(vec(T) *v, T x) { /* ... */ return 1; }
int vec_banner(void) { return 42; }  /* an ordinary member of the module */
```

`vec(int)` is then a type in any file that imports `vec`. Each declaration in the file goes to one of four groups, by the parameters it uses:
- **The template's parameter** (`vec_push(T)`): copied for each instance, and called as `vec_push(int)`.
- **The function's own type argument** (`box_get(U)` with `box(U)`): a generic member, copied for each explicit argument. It has no owner: `box_get(int)` is `box_get_int`.
- **Both** (`option_map(T, U)`): copied for each owner and explicit argument, and called as `option_map(int, float)`, or by its dispatch symbol with `dispatch=c11` or `builtin`, which reads `U` from the call.
- **Neither**: an ordinary member, compiled once in the module's own file. It can use the template with concrete types, `vec(int)` and `vec_push(int)`, and stays one function. The instance's type comes from the header, and it may hold the module's own types by value, as `option(T)` holds its module's `enum option_tag`: a unit that uses an instance of its module's template gets the module's types from the header, ahead of the instance's, and leaves its own out. The editor reads the file as written, with its types after the header: there the instance's type is defined at the template's own head, `struct option(T) {`, which comes after the types it holds, so the file reads as C. The module's other files read the template's file's types in the editor when that file has a `fileid`, as for any type used across files of one module.

The module's file splits into a module unit and a template unit, and the build compiles the module unit from `.automod/units/`. This works with unity on or off, with fragments on or off, and with `templates=inline` or `templates=source`. Every other file of the module is compiled from a unit too. The language server shows the template's own file the same way: the editor default, `typedef int T;`, gives the template's own names a type. A parameter's own editor default is a private `typedef` or `#define`, as above.

Remove the template line and the unit goes with it.

### Generic functions

A function with type parameters is a generic function: its list follows its name, `NAME(T, ...)(params)`, and each set of types a call names makes one copy of it. It needs no template and no type: any module can declare one, with any name, and each one has its own list.

```c
/* num.c */
#define module num
#include "mod.h"
// -- private
typedef int T;
// -- private
typedef int A;
// -- private
typedef int B;

T max_of(T)(T a, T b) { return a > b ? a : b; }
A first(A, B)(A a, B b) { (void)b; return a; }
T max3(T)(T a, T b, T c) { return max_of(T)(max_of(T)(a, b), c); }

int num_biggest(void) { return max_of(int)(3, 9); }  /* an ordinary function of the module */
```

```c
max_of(int)(3, 4);          /* max_of_int */
max_of(double)(2.5, 1.0);   /* max_of_double */
first(char, double)('q', 1.0);  /* first_char_double */
```

A copy is named by the function and its arguments, `max_of_int`, and returns what its types make it return, so `max_of(double)(1, 2)` is a `double`. Each function is copied on its own: a call of `max_of(int)` makes `max_of_int` and nothing else, so a function that only compiles for some types, such as `int len_of(S)(const S *s) { return s->len; }`, is fine as long as each call names one of those. A copy's body can call the module's other generic functions with its own parameters, `max_of(T)`, and those copies are made too.

The module's own files call its generic functions as they call its other functions, with no import, in the file that defines them and in the module's other files, in either order. The functions' bodies can use the module's macros and types, a generic function can be declared before it's defined (`T twice(T)(T x);`), and the editor reads each file as C, with every copy declared. A function's list names every type its head uses, as [Explicit type arguments](#explicit-type-arguments) describes. A private generic function, under `// -- private`, can be called from its own module only, and a `static` one is copied as any other is. With `dispatch=c11` or `builtin`, each one gets a dispatch symbol that reads its types from the arguments, `max_of_(3, 4)`, as a template's functions do.

A generic function in a module with a template is the template's when it applies the template, as `vec_push(T)` and `first_or(T)(const vec(T) *v, T d)` do, names one of the template's types or macros (`vec_iter`, `#define For vec(T)`), or uses a parameter of the template's that its own list doesn't name: it's copied with each of the template's instances. Any other is a generic function of its own, whatever its parameter is called: `U ident(U)(U x)` and `T twice(T)(T x)` in the module `vec` make no `vec` instance, so `twice(long)` makes `twice_long` and nothing else. A generic function can't have a template's name, and two declarations of one function must name the same parameters.

The module that declares a generic function is compiled from its unit, as a template's module is. Each of the module's files gets one, which defines the copies it calls after its own code, where the module's types are defined.

## Signatures and functors

A signature states what a module must define. It's declared in a file of its own, which isn't compiled into the program. The file includes `mod.h`, so it is C on its own: the editor reads it, and `cc -fsyntax-only ordered.c` checks it:

```c
/* ordered.c */
#define signature Ordered
#include "mod.h"
typedef struct t t;
int compare(const t *a, const t *b);
```

The signature's names need no prefix: they have no meaning on their own, so `t` and `compare` are fine. A module that asserts it gets the prefix of the module's own name, so these are `IntOrd_t` and `IntOrd_compare`.

A module asserts that it satisfies the signature on its definition line, with a colon:

```c
/* intord.c */
#define module IntOrd: Ordered
typedef int IntOrd_t;
int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x < *y ? -1 : *x > *y; }
```

The hub checks the assertion. The module must define `IntOrd_t` and `IntOrd_compare`, with types that match the signature after its names are mapped. Parameter names don't matter. A mismatch is reported on the assertion line, with the two declarations. The [editor](editor.md#what-the-editor-shows) shows the same error.

A signature can require a template too. In `container.c`, `typedef struct Container_box(T) Container_box(T);` says that a module asserting `Container` declares a template with one type parameter, named by the same suffix rule as the signature's other names: `vec_box(T)`. The hub checks the template's parameter count, not its parameter names, and a missing template is reported at the assertion, as `vec does not define the template 'vec_box' (required by Container)`. A functor whose signature parameter requires a template gets the same check at each application: `Bag(vec)` needs `vec` to declare `vec_box`, and inside `Bag`, `C_box(int)` is then `vec_box(int)`. The template's keyword must match too: a struct template asks for a struct, not a union. Parameter names aren't checked, as for functions, since only the count and the kind are part of the template's shape. In the signature's own file, each such name is a macro that names the type, so the declaration compiles there too.

A signature isn't imported. `#define import (Ordered)` is an error.

### Functors

A functor is a parametric module: `#define module Set, (O: Ordered)` takes modules. A parameter whose kind is a signature accepts any module that satisfies it. A functor's parameter list takes signature parameters only, so `module` names the functor, and one list can't mix them:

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

A functor's own names need no prefix either. The functor's `insert` and `size` are `IntSet_insert` and `IntSet_size` once `Set(IntOrd)` is applied.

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
- A module that asserts a signature can't include `mod.h`; a signature file can. The assertion line reads as a C macro call, so the header's gates fail to compile. Such a module declares what it uses. Parametric modules (templates and functors) can include `mod.h`, and so can any module that doesn't assert a signature.

## Names

Every name in a program is a C name, so names have to be unique, and some are renamed. This table has the rules, and the sections above have the details.

| Name | Rule | Example | Checked |
|---|---|---|---|
| Declaration in a plain module | Any name. Keep it unique across the project; a module prefix is the usual convention | `geom_dist2` | No. A clash shows up at link time |
| `static` function in a plain module | Private to its file | `static int helper` | — |
| Template's type | Start with the template's name, then `_` or nothing; an instance adds its arguments after the name | `vec`, `vec_ref`; instance `vec_int` | Yes |
| Template's function | Any name; an instance adds its arguments after the name | `vec_push`; instance `vec_push_int` | Yes |
| Generic function | Any name; a copy adds its arguments after the name | `max_of`; copy `max_of_int` | Yes |
| Helper macro in a private region | Exempt | `#define For vec(T)` | — |
| Signature's names | Written without a prefix (`t`, `compare`); a module asserting the signature gets its own prefix | `IntOrd_t`, `IntOrd_compare` | Yes |
| Functor's own names | Written without a prefix (`insert`, `size`); each instance gets its prefix | `IntSet_insert` | Yes |
| Module satisfying a signature | The module's name, then the same suffix | `IntOrd_t`, `IntOrd_compare` | Yes |

A plain module's name isn't a prefix requirement, and two plain modules that both declare a non-`static` `dist2` aren't caught by automod. The linker reports `multiple definition`. 

### Unprefixed names

A plain module can write its own names without the prefix. With `#define unprefixed` in its files, `push` in module `vec` is `vec_push` to every file that imports `vec`:

```c
/* vec.c */
#define module vec
#define unprefixed
#include "mod.h"
struct t { int items[8]; int len; };
int push(struct t *v, int x) { return v->len++, x; }   /* the importers' vec_push */

/* app.c */
#define module app
#define import (vec)
#include "mod.h"
int app_run(void) { vec_t a = {{0}, 0}; return vec_push(&a, 1); }
```

The build compiles a copy of each file of the module, in which each name the module declares is renamed `<module>_<name>`, and the header declares the prefixed names. The source keeps `push`, and the copy keeps every line, so an error points at the source line. Every file of the module is renamed together, so `helper`, declared in one file and called from another, is `vec_helper` in both. Static names keep their names, and so does `main`.

The main type is `t`, which is `vec_t` to importers, as in OCaml. A declaration named like the module itself, such as `struct vec`, is refused, with the suggestion to name it `t`. Two things are refused: a declared name used as a member (`p->push` in the same file), since renaming it would break the access, and a file that already uses the prefixed form (`vec_push`) for something else. A template with `#define unprefixed` renames its members the same way: `push(T)` becomes `vec_push(T)`, and its instance is `vec_push_int`. The template's own type is `t(T)`, which is `vec_t(T)`, and its instances are `vec_t_int`.

This is a prototype. Macros keep their names, and a macro body that uses a declared name isn't renamed, so write such a macro with the prefixed name. Enum constants keep their names. A local variable with a declared name is renamed with it, and the editor shows the source's names, not the prefixed ones. Signatures and functors don't need the marker: their names need no prefix by default, as [Signatures and functors](#signatures-and-functors) describes.

## Macros and preprocessing

A `#define` in a module's file reaches its importers, under the same `#if`. Three things don't: `module`, `import`, and `fileid`; macros in a private region; and macros the file later `#undef`s.

Macros are expanded by a built-in preprocessor (`--cpp=local`), which reads your project's headers. It doesn't read system headers, so a macro from one, such as `INT_MAX` in an array size, is unknown to it. For those, use `--cpp=cc`, which runs the system preprocessor once. See [config.md](config.md#the-preprocessor).

### Statement expressions

A statement expression in a module's file is lowered in the unit, where its value's use is plain C:

- `({ BODY });` stands alone as a statement: the block `{ BODY }`.
- `T x = ({ BODY });` is a declaration `T x;` and a block that assigns `x` from the block's last statement. The declared type is the one written, so the lowering doesn't need the analyzer. Wrapping parentheses, as in `(({ ... }))`, are allowed.
- `return ({ BODY });` is a block whose last statement is returned.

A statement after an `if`, `while`, `for`, or `switch` head counts as a statement, and nested statement expressions in a body are lowered the same way. A `__extension__` before one goes too. The line count stays the same, and a file with one gets a unit, as a file with `auto` does.

A macro whose body holds a statement expression (directly, or through another macro) is expanded where the module uses it, before the forms above are lowered. The macros come from the module's file and the headers it includes, read with the build's `-std`, `-D` and `-I` from `cflags`. A header that isn't found is skipped, so a macro from it stays unexpanded. The expansion is one line per invocation, and the line count stays the same.

A statement expression that is the right operand of `&&` or `||`, or a branch of `?:`, is guarded: its block runs only when the condition selects it. The condition is the operand to the left of the operator (or the `?:` condition), and it must be pure, with no calls, assignments, increments, or commas, since it's evaluated twice. `T v = c && ({ ... })` becomes a `T v = 0` declaration, `if (c) { ...; v = e; }`, and `c && v`; `c ? ({...}) : d` and `c ? d : ({...})` are guarded the same way, with `if (c)` and `if (!(c))`. A condition that isn't pure leaves the expression as written.

Any other statement expression is an operand: `n + ({ ... })`, an argument, or an assignment's right-hand side. Its block is hoisted before the statement, as a declaration of the value's type and a block that assigns it, and the expression becomes that variable. The type is the analyzer's, so a value with no C name (an anonymous struct, an array) or of type `void` stays as written. The block runs before the rest of its statement, which is the order gcc and clang use for a statement expression beside a call. An operand is left as written when the statement has a top-level comma, a conditional operator that isn't directly before it (or sits in parentheses), a statement that starts with `else`, `case`, `default`, `goto` or `switch`, or a block whose statements can't be placed (a top-level comma or a keyword in the wrong place). A statement expression inside another one's block is lowered first: the unit is analyzed and rewritten again until nothing changes, so the outer block is lowered once its inner ones are. A statement expression in an `else if` head gets its own block inside the `else`, closed after the whole if. A plain statement right after an `else` or a `do` (with no braces) gets braces around it when it's lowered, so the hoisted block has a place to go. A statement expression in the head of an `if` is hoisted before the `if`, and one in a `while`, `for` or `do` condition makes the loop run its block each time the condition does: `while (1) { block; if (!(cond)) break; body }`, a `for` keeps its init and step in the header, and a `do` uses a first-pass flag, so `continue` still runs the step or reaches the condition. A loop's body is any statement. Those still contain GNU syntax when left. A template's instances are code in the views headers: the statement-level forms (a statement, an initializer, a return, a plain statement after an else) are lowered there too, since they need no types. An operand or a condition in an instance's body is lowered too: each instance is analyzed as its own text, the way its auto declarations are typed, and rewritten in its source before the views are made. A condition inside parentheses (`x + (k > 0 && ({...}))`) is left as written, since its guard would run before the statement's earlier side effects.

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
