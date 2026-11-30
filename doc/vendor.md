# Vendored packages

A project can use another automod package from source. Its files are copied into the project with every name it declares prefixed, so the package's `vec` and your `vec` never meet. The prefix is yours to choose, not the package's.

## Using a package

Put the package's folder in the project, then name it in `automod.conf`:

```
out=mod.h
vendor.my_vec=./vendor/foo
```

A package folder can also be a project of its own: with an `automod.conf` in it, it writes its own `mod.h` beside its files, so its files compile in the editor as they are. The copies leave that generated header out.

`vendor.PREFIX=DIR` names a package by its prefix, and the value is the package's folder. Each prefix is a key of its own, so a project can have several packages, and each one's prefix must be unique. Two prefixes that are equal, or where one is the other followed by `_`, are refused, since they'd name the same things. A line in the old `vendor=DIR as PREFIX` form is refused with the new form.

Run `automod hub` with your project's files, as usual. The hub renames the package's `.c` and `.h` files with the prefix into `.automod/vendor/PREFIX/`, and compiles them with your project. Your code uses the prefixed names:

```c
/* app.c */
#define module app
#define import (my_vec)
#include "mod.h"

int app_run(void) {
    my_vec(int) v = {{0}, 0};     /* the package's vec(int) */
    my_vec_int_push(&v, 3);
    return my_vec_int_total(&v);
}
```

A module the package calls `vec` is `my_vec` in your project, and its functions are `my_vec_push` and so on. Your own module can't use the prefix: `module my_vec` is refused.

## Importing a whole package

`package(NAME)` in an import list stands for every module of the package `NAME`, the prefix you configured:

```c
/* app.c */
#define module app
#define import (package(my_vec))
#include "mod.h"
```

It works in an export list too, where it passes the whole package on to the importers of the exporting module. As with any export, the module must import what it exports, so the two lines go together:

```c
#define import (package(my_vec))
#define export (package(my_vec))
```

`package(NAME)` doesn't count toward the 32-module limit on a file's import list. An unknown package name, or a package with no modules, is an error at the import line. A package's own files can't name a package, since their imports are the package's, so the hub refuses a package that does. In a project with vendored packages, `package` is a macro while the header is read, so a module there can't call a function named `package`.

In the header, the package is one marker, and each module of the package has one test on that marker, so the header doesn't grow with the package's size. The build side works the same way: a file that imports the whole package depends on the package's stamp, which changes when any member's signature does (see [build.md](build.md#stamps)).

## What the copies are

Each copy is the package's file with its names changed, and nothing else. A diff against the package shows only identifiers. The copy keeps the package's line numbers, so an error in the copy points at the same line of the package. Each copy ends with a line that says it's a copy and shouldn't be edited. `.automod/vendor/PREFIX/rename.map` lists every name that changed, and the macro calls that were expanded. `.automod/vendor/PREFIX/from` names the package's folder, so the editor's go-to-definition goes to the package's file, on the line that defines the name.

The hub writes the copies on every run. An edit to the package reaches your build on the next `automod hub`, and the language server picks it up when it regenerates the project.

The package's own `automod.conf` isn't read. Your project's settings apply to its copies, such as `dispatch`, `templates`, and `typedefs`. A package folder with its own `automod.conf` is still a separate project in the editor, and its `mod.h` is its own. Your project uses only the copies.

## Names the package declares

The renamer changes the names the package declares: functions, variables, types, enumerators, macros, module and signature names. It doesn't change a name the package only uses, such as a system function, and it doesn't change member names or labels. Declarations that don't define anything in the package, such as `int printf(...)`, are left alone.

File-scope macro calls that declare names, such as `DEFINE_ADD(int)`, are replaced in the copy by their expansion, renamed. The copy keeps its line count, and the map lists each expansion.

## What's refused

The renamer stops, and writes nothing, when it can't tell what a name refers to:

- a macro call at file scope to a macro the package doesn't define, or a macro defined more than once;
- a macro call followed by a block;
- a `typedef struct X ...` where the package doesn't define or declare `X`. Write `struct X;` if the package owns it;
- a quoted `#include` of a file in the package's folder that isn't passed in, which would leave its declarations unrenamed;
- a prefix that would collide with a name the package already uses.

The hub also refuses a file of your own that's in the copy folder and isn't a copy, so your files there are never replaced.

## What's not covered yet

- **Clashes with your own names.** A function of yours named `my_vec_x` clashes with the package's `vec_x`, as two same-named functions would in any C project. The compiler reports it. The fix is on your side: rename your code with `automod rename`, using a prefix of your own, which gives it a different set of names.
- **Packages that use `main`.** A module named `main` is refused, since `main` is a program's entry point. A library has no `main`.
- **Names the renamer can't see.** A name the package gets from a header that isn't in the folder, or from a macro defined outside it, is left as it is.
- **Real libraries.** The renamer and the hub are timed on generated packages of up to 1000 files, and it hasn't been run on a real library.

The renamer itself, `automod rename`, is documented in [config.md](config.md#commands). The tests are `tests/cases/rename`, which checks the renamer against clang's AST, and `tests/cases/vendor`, which checks the hub and the copies, and `tests/lsp/test_vendor.py`, which checks the editor's view of them. The times are in [performance.md](performance.md#vendored-packages).
