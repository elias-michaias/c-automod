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

A template is a module with type parameters. The parameters are on the module line, each with the kind `type`:

```c
/* vec.c */
#define module vec(T: type)
#include "mod.h" // IWYU pragma: keep
#include "types.h" // IWYU pragma: keep

// -- private
#define T int   /* default for editing; every instance replaces it */

struct vec { T items[16]; int len; };
int vec_push(struct vec *v, T x) { /* ... */ }
```

A file uses a template by calling it, and imports the template to see its instances:

```c
#define module app
#define import (vec)
#include "mod.h"

int app_run(void) {
    struct vec(int) a = {{0}, 0};   /* vec(int) is vec_int */
    struct vec(cstr) b = {{0}, 0};  /* vec(cstr) is vec_cstr */
    vec_int_push(&a, 1);
    vec_cstr_push(&b, "x");
    return 0;
}
```

Build it like any project. The template isn't compiled, and there are no instance files:

```sh
automod hub -o mod.h vec.c app.c main.c
cc -std=gnu11 -Wall -Wextra -I. -c app.c main.c
cc -o demo app.o main.o
```

- **Calls.** Every `vec(...)` in a project file is a call. Each argument must be one identifier, so typedef a compound type first (`typedef const char *cstr;`). The call's name is the template's name and the arguments joined with `_`: `vec(int)` is `vec_int`.
- **Macro.** Automod writes the template's macro into `mod.h`: `#define vec(T) vec_##T`, or `map_##K##_##V` for two parameters. Don't write it yourself.
- **Several parameters.** `#define module box(T: type, U: type)` takes two arguments: `box(int, float)` is `box_int_float`, and the macro is `#define box(T, U) box_##T##_##U`. Two calls whose names would be the same, such as `box(a_b, c)` and `box(a, b_c)`, are an error.
- **Names.** Each name the template declares is renamed per instance: `vec` becomes `vec_int`, and `vec_push` becomes `vec_int_push`. Those names must start with the template's name, `vec` or `vec_`. Anything else is an error, since two instances would define the same name.
- **Imports.** A file sees an instance only if it imports the template (`(vec)`), or the instance's name (`(vec_int)`). A call without an import is an error, so the import line says what the file depends on.
- **Nested calls.** A call inside a template's body, or inside a `#define`, instantiates the other template too. A `vec(T)` whose impl is `#define Impl Into(T)` creates `Into_int` for `vec(int)`. A template calling itself is fine.
- **Instances need their imports.** Wherever an instance is visible, the modules its template imports are visible too, since the instance's code uses them. A file that imports only `(vec)` can still use `vec(int)`, even when `vec` imports `(Into)`.
- **Code.** An instance's code goes into `mod.h`, in the template's order, inside the `#if` that says which files see it. There is no instance file to build. Every file that sees an instance compiles its own copy of it, so a function is `static inline`. A variable in a template must be `static`, since each copy is per file. The instance's `#line` directives point at the template, so errors and go-to-definition land there.
- **Private.** In a template, types and typedefs are always public: a file that uses an instance needs them. `// -- private` applies to functions, variables, and helper macros (see below). It keeps a function or variable out of the module's API, so other files' declarations can't depend on it, but its code still goes into the header, because the instance's functions can use it.
- **Helper macros.** A macro in a `// -- private` region, or one the template `#undef`s, is a helper. It isn't checked against the template's name, so a helper like `#define For vec(T)`, used by a definition after it, is fine. A helper whose name starts with the template's name is still renamed per instance. Any other macro must start with the template's name, like the names above.
- **Static helpers.** A `static` function or variable in a template is renamed per instance too, so `static int vec_clamp` becomes `vec_int_clamp`. The same prefix rule applies. Like any `static` function, one that a file never uses warns there under `-Wunused-function`; make it `static inline` to silence that.
- **Macros that define functions.** A macro call can define a function, such as `DEFINE_GETTER(length)`, and automod doesn't check its name. The macro has to make a name per instance: a `#define For vec(T)` before it, in a `// -- private` region, does that. Put any such `#define`s in a private region too, since a public macro must start with the template's name.
- **Forwarding macros.** `dispatch=c11` or `dispatch=builtin` in `automod.conf` adds one macro per template function, named as the function: `vec_push(&v, x)` calls the instance whose pointer type `v` has. The template's own file skips them, since it declares the functions under those names. `c11` selects with `_Generic`; `builtin` uses GCC/Clang's `__builtin_choose_expr`, for C99. `dispatch=off` (the default) adds none. A type no instance has is a compile error. The first argument of an operation must be a pointer to the instance's type, such as `vec_int *`.

> **Dispatch macros need more work.** They're the least finished part of the template support:
> - They dispatch only on the first argument, and only when it's a pointer to the instance's type (`vec_int *`, or `struct vec_int *`, and their `const` forms). A value rather than a pointer gets the `automod_no_instance` error.
> - Operations with no arguments get no macro.
> - They're global macros, so one can shadow an unrelated function of the same name.
> - `c11` needs `_Generic`, which is C11, and `builtin` needs GCC or Clang. Neither mode is checked against the `-std` you compile with, so a mismatch shows up as a compiler error rather than a clear message.
> - The macro takes exactly the template's arity, so a call with extra arguments breaks.
- **Pruning.** Each run removes what an older run wrote: the instance sources from before the header-only layout, and module signatures that are gone. It only removes files marked as generated for the same header, so your own files and other headers' output stay. The language server prunes the same way, as it regenerates.
- **Aliases.** A type used as an argument must be declared in a header the template includes. The header needs an include guard, since `mod.h` includes it too.
- **`#define T int` under `// -- private`** is the default for editing, so clangd can open the template alone. Instances drop it.
- **Go-to-definition.** On `vec` it goes to the template's module line, and on `vec_push` (a forwarding macro or the template's function) to the template's declaration of it.

Limits:

- A parameter name is reserved inside the template: don't use it for a field or a variable.
- Parameters are types only, and a template can't call itself.
- `automod hub` and `automod lsp` build instances. `gen`, `link`, and `print` refuse templates.
- A relative `#include` inside a template is resolved from the template's directory, then written relative to the header, the same as any other include.
- A call inside a disabled `#if` branch still counts.

## Signatures

A signature says what a module must define. It's declared in its own file, which isn't compiled and isn't a module:

```c
// ordered.c
#define signature Ordered
typedef struct Ordered_t Ordered_t;
int Ordered_compare(const Ordered_t *a, const Ordered_t *b);
```

A module asserts it on its definition line, with a colon:

```c
// intord.c
#define module IntOrd: Ordered
typedef int IntOrd_t;
int IntOrd_compare(const IntOrd_t *x, const IntOrd_t *y) { return *x < *y ? -1 : *x > *y; }
```

- **Names.** A signature's names start with its name and `_`. The module must define the same suffix under its own name: `Ordered_t` needs `IntOrd_t`, and `Ordered_compare` needs `IntOrd_compare`.
- **Types.** The module must define the type, as a typedef or a struct tag.
- **Functions.** The module must define the function with external linkage, and its type must match after the signature's names are mapped and typedefs are expanded. Parameter names don't matter.
- **Not imported.** A signature is found by name across the input files. `#define import (Ordered)` is an error, since a signature is asserted, not imported.
- **Templates.** `#define module box(T: type): Sized` on a template asserts the signature on each instance, so `box_int` must define `box_int_t`.
- **Functors.** A parameter whose kind is a signature takes a module: `#define module Set(O: Ordered)` takes a module that satisfies `Ordered`. The body refers to the argument by its parameter prefix, so `O_t` and `O_compare` become `IntOrd_t` and `IntOrd_compare` for `Set(IntOrd)`. A `#define` names the instance: `#define IntSet Set(IntOrd)` makes the instance `IntSet`, so its symbols are `IntSet_insert` and `IntSet_t`. Without a name, `Set(IntOrd)` is `Set_IntOrd`. Two names for one call give two separate instances, and a name can't be used for two different calls. Only a project file's `#define` names an instance: a template's own defines, such as `#define For vec(T)`, are helpers. The name is also a C macro, so a bare `IntSet` in code expands to `Set_IntOrd`; reach the symbols as `IntSet_insert` and so on.
- **Functor results.** `#define module Set(O: Ordered): SetS` also asserts the result signature. It's checked on the functor's own names, before any application, and again on each instance.
- **Functor arguments.** Each argument is checked against its signature at the call, so `Set(Other)` reports the missing function at the call. The instance imports its arguments, so a file importing only `(Set)` still sees `IntOrd`.
- **Applying.** A call like `Set(IntOrd)` works wherever a template call does: in code, or inside a `#define`. Its arguments must be modules, and a file that calls it imports the functor, `#define import (Set)`.
- **`type` is reserved.** It's the kind of a type parameter, so a signature can't be named `type`.
- **Several.** `#define module foo: A, B` asserts both.

## Preprocessing

By default (`--cpp=local`), a built-in preprocessor expands macros, `#if`, `defined`, `#` and `##`, and reads project headers for their macros. It doesn't read system headers, so a macro from one (such as `INT_MAX` in an array size) is unknown to it. For those projects use `--cpp=cc`, which runs the system preprocessor once with `--cpp-flags`; pass the same `-I` and `-D` flags the build uses.

A `#define` in a module's own file is exported under the same `#if` context. Exceptions: `module`, `import`, and `fileid` are not exported, nor are macros marked private or later `#undef`'d.

## Building the examples

`make check` builds and runs [`example/c99`](../example/c99/) (default mode), [`example/c11`](../example/c11/) (c11 mode, no `-Wpedantic`), the `--cpp=cc` path, the LSP test, and the negative tests.
