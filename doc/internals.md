# How it works

automod is a module system for C in one C99 file, `automod.c`. You write C files, each with a few extra `#define` lines, and automod writes one header, `mod.h`, and build files. It doesn't compile your code and doesn't change your sources: where a file needs rewriting (generic code, `auto`, unprefixed names), the build compiles a generated copy of it.

The trick is that it gets most of its work from C's own preprocessor, and from C's rules about names and types. This page explains the pieces in the order a run uses them, and the C limitation each one works around. The source is in `automod.c`, and its sections are marked with banners such as `---------- lexer ----------`.

## The pipeline

1. **Lex.** Each module file becomes a stream of tokens: identifiers, numbers, strings, punctuation, and one token for each whole preprocessor line, with its continuations. The lexer also reads the `// -- private` comments, and marks the declaration that follows.
2. **Scan.** A small scanner splits each file into top-level items: functions, typedefs, structs, macros, and variables. It tracks brackets, and tells the kinds of item apart by the token before the `{` or the `=`. It doesn't parse expressions, and it doesn't parse types. The source calls this "a lexer with a small parser, not a C compiler".
3. **Resolve.** The hub reads the `module`, `import`, and `export` lines and works out the module graph. For each file it works out what the file can see, makes the generic instances the program uses, and checks signatures against the items the scanner found.
4. **Emit.** One header, `mod.h`, declares everything the modules export. Each module is wrapped in a preprocessor gate that's true only for the files that can see it. The build files and the signatures go in `.automod/`.

## The C limitations, and what automod does about them

| C doesn't have | What automod does |
|---|---|
| Modules. Headers are textual, and the include order matters. | One header holds every module. Each file sees its own part, chosen by `#if` gates. |
| Generics. | A generic's tokens are copied, with the arguments substituted. The C preprocessor names each instance by token pasting. |
| Type inference. | A call names its instance's types, or a dispatch macro picks the instance from the argument types; the hub's own type analyzer finds the instances those calls need. |
| Namespaces. Every name is global. | Visibility is per module, through the header's gates. Names stay global, so modules prefix them by convention, and `unprefixed` adds the prefix for you. A generic's names are renamed for each instance. |
| A way to test which module a file is, or what it imports. | Macro existence. `CMOD_EQ` is true when a macro with a given name is defined. |
| Prototypes, or the knowledge of what's declared where. | The header declares every public name, so no prototypes are needed. |

## Generics without a parser

A generic is a function or a type with type parameters after its name, `max_of(T)` or `struct vec(T)`. automod doesn't parse its body. An instance, such as `vec(int)`, is the generic's tokens, copied, with three rewrites:

- a parameter, such as `T`, becomes its argument, `int`;
- a name the generic declares is renamed with the instance's arguments, so `vec_push` becomes `vec_push_int`, and `struct vec(T)` becomes `struct vec_int`;
- the parameters' editor placeholders are dropped.

Here is the instance the quickstart's `vec` makes for `int`, as it appears in `mod.h` (trimmed):

```c
struct vec_int { int *items; int len, cap; };

static inline int vec_push_int(struct vec_int *v, int x) {
    ...
}
```

Why there's no parser:

- **Generic code doesn't need to be valid C on its own.** `T` only becomes a type in the instance. Token substitution doesn't care.
- **It's fast.** An instance is one pass over the generic's tokens.
- **The C compiler checks the result.** The instance is ordinary C, and its `#line` directives point errors at the generic, which is what you edit.
- **Only what's used is made.** A generic with no calls produces no code.

The costs: parameters are types only, a generic's body is checked only when an instance of it is compiled, and other types a generic type declares must start with its name, since that's how an instance renames them.

The C preprocessor names the instances. For each generic, the header defines a macro that pastes the arguments onto the name, `#define vec_push(T) vec_push##_##T` (through a second macro, so a macro argument is expanded first), and `vec_push(int)` becomes `vec_push_int`. So automod copies the code, and the preprocessor names it.

### How a file with generic code is split

A file is read once, then split. Each generic function that doesn't use a generic type becomes a generic of its own, whose text is the file with everything else blanked, so a call of it makes that function and nothing more. A generic type collects the declarations that depend on it: the functions that use it with its parameters, and the types and macros it declares. The rest is the module's ordinary code, written to a copy in `.automod/units/` with the same line numbers, which is what the build compiles.

The `#include` lines at the top of a file are its dependencies. Instances don't copy them: the header writes each one under a guard of its own, `CMOD_INC_<hash>`, in the module's section and in each instance's, so a translation unit reads it once however many of those it sees, and a unit leaves its own top includes to the header. An include among the declarations is part of the generic code, and each instance keeps it.

A unit that uses instances of its own module's generics includes the header twice: at the top, where the instances' functions are declared, and again at its end, where they're defined, after the file's own types. When an instance's type holds one of the module's types by value, the header defines the module's types for that unit and the unit leaves its own out. The editor reads the source, not the unit, so there the header declares the instance's type and the generic's macro defines it at the generic type's own head, `struct option(T) {`, which must come after the types it holds. That one use takes the instances' definitions before its own and restores the plain macro (`#pragma push_macro`, `_Pragma("pop_macro")`).

### Dispatch

C has no type inference, so a call names its types, `vec_push(int)(&nums, 3)`. With `dispatch=c11` or `builtin`, automod also writes a dispatch macro, `vec_push_`, that compares the types of the arguments with each instance's, in argument order, and calls the one that matches, with `_Generic` or `__builtin_choose_expr`. A type no instance has selects `automod_no_instance`, which doesn't exist, so the mistake is an error.

## The types pass

A dispatch call can only select an instance that exists, and which instances a program needs depends on the types of the calls' arguments: `option_map_(&a, half)` needs `option_map_int_float` because `half` returns a `float`. So the hub reads those types with its own type analyzer, which reads preprocessed C and types its expressions the way clang does. The same analyzer types `auto`, `typeof`, and statement expressions for their lowering.

Before its own build, the hub runs a child (a fork on POSIX; on Windows, the same command run again). The child builds the project up to a header without dispatch macros, `.automod/types/mod.h`, then types every caller and every instance body in rounds:

1. The instances asked for so far that the header doesn't have yet are declared in `.automod/types/synth.h`, so calls to them have types.
2. A function with type parameters of its own, such as `option_map(T, U)`, is probed: a small declaration of its parameters, for each instance of its type, tells the analyzer how to match a call's arguments to its own `U`.
3. Each unit is typed, and each dispatch call's argument types ask for the instance they select. A call whose instance isn't declared yet waits for the next round.

The rounds stop when one asks for nothing new. The child writes what it found to `.automod/types/tuples.txt`, and the parent makes those instances like any other. The types pass runs when dispatch is on or the build is monomorphized (the default), which is why such a project takes longer to build.

Most of a round is cached. The units read `decls.h`, the header with every function body replaced by its prototype and without comments or `#line` directives, so editing a body or a comment doesn't change what callers read. Each unit's results are cached in `.automod/types/cache/` under a hash of everything the analyzer reads, so a rebuild that changes nothing a unit reads skips it: on a dispatch project of 60 instances, a repeated `automod hub` takes 28 ms instead of 325 ms. Units are analyzed in parallel, one worker per CPU up to eight. The analyzer reads text preprocessed by automod's own preprocessor, and falls back to the system's when that leaves a name unresolved. It knows the compiler's builtin functions as declarations, and declares only those a unit names.

## Functors: composition by substitution

A functor is a parametric module, with a signature parameter: `#define module Set, (O: Ordered)`. Applying it, `Set(IntOrd)`, is the same operation as making a generic instance, except that the argument is a module, not a type.

- A parameter's name, used as a prefix, is replaced by the argument's name. `O_t` becomes `IntOrd_t`, and `O_compare` becomes `IntOrd_compare`.
- The functor's import list is rewritten the same way. The instance's `O` becomes an import of `IntOrd`, so it sees `IntOrd`, and nothing else is imported for it.
- The argument is checked against the signature. The hub compares the names and the types of the items the scanner found in `IntOrd` with those of `Ordered`, and reports the line where they disagree.
- `#define IntSet Set(IntOrd)` names the instance. The hub reads the alias from the `#define`, so the instance's functions are `IntSet_insert` and so on, and the alias is local to the file that writes it.
- A functor takes one parameter per module, `#define module Table, (K: Ordered, V: Showable)`, and each argument is checked against its own signature. The instance is the functor's text with each parameter replaced by its argument, so `Table(IntOrd, Name)` calls `IntOrd_compare` and `Name_show`.
- A file can export an instance it applies itself, without importing that name. Each instance records the file that asked for it, so the export check accepts the name when that file is the same one. An instance another file applied, or a name the file doesn't define, is still refused.

## Visibility is preprocessor state

The header is the same for every file in the project. Each file's view is chosen by the preprocessor, from the `module` and `import` lines the file wrote before it included `mod.h`. Each module's declarations are wrapped like this (from the quickstart's `mod.h`, trimmed):

```c
#if CMOD_EQ(CMOD_THIS, odd) || CMOD_HAS(odd, import)
#ifndef CMOD_PUB_odd
#define CMOD_PUB_odd
...
#endif
#endif
```

The condition is built from four parts, all defined in the header:

- **`CMOD_THIS`** is the module the current file says it is. It's made by `CMOD_MOD_NAME`, which takes the first argument of a macro call and ignores the rest, so `vec, (T: type)` gives `vec`.
- **`CMOD_EQ(a, b)`** pastes its arguments into a name, `CMOD_EQ__a_b`. The header defines that name as `1` only when `a` and `b` are the same module. So a name comparison is a test for whether a macro exists, which the preprocessor can do and C can't.
- **`CMOD_HAS(m, import)`** is true when the file's import list names `m`. The import list is the value of the user's `import` macro, a tuple such as `(even, odd)`. `CMOD_STRIP` removes the parentheses, and a chain of `CMOD_O1`, `CMOD_O2`, and so on, sized by counting the arguments with `CMOD_N`, tests each name in turn. The chain's length is the reason for the limit of 32 imports per file.
- **Exports** are gates too. A module's gate also includes the gates of the modules that export it, so importing an exporter makes the modules it exports visible.

The header also guards itself:

- A file that includes `mod.h` without defining `module` first gets an `#error`.
- A file with no `import` line gets an empty one. The header defines `import` as `()` when `module` is defined and `import` isn't. That's the `CMOD_AUTO_IMPORT` default.
- The header `#undef`s `module`, `import`, and `export`, and in a project with vendored packages `package` too, so your own code can use those names after including it.

## Macros are data

Each automod keyword is a macro, and its value is a token stream the hub reads: `#define module Set, (O: Ordered)`, `#define import (even, odd)`, `#define export (geom)`, `#define signature Ordered`. The lexer keeps each directive as a single token, so the hub can read the arguments however it likes, including the comma form that separates a functor's name from its signature parameters.

Because these are real macros, the same lines work in an editor. clangd, or any C preprocessor, reads `#define import (even, odd)` as an ordinary macro that nothing uses. Generic code is valid C to the editor as well, with a placeholder such as `#define T int` in its private region, so the editor can parse and check the file.

`package(NAME)` in an import list is a marker token. In a project with vendored packages, the header defines `package(P)` as `CMOD_PKG_P`, and each module of the package tests that one marker. A whole package is one test, however many modules it has.

## One header, many views

The header is one file, so every translation unit reads the same text, and the gates decide what each one gets. A file that imports `odd` gets `odd`'s declarations, and a file that imports nothing sees only its own module. The compiler never sees a declaration the file can't use, so a missing import is an error at the call site, which is the place to fix it.

The header also keeps each module's code once. Each module has a `CMOD_PUB_<name>` guard, so a module is defined once per translation unit even when several gates are true.

With `views=on`, `mod.h` becomes a small file that picks the module's view with `#define module`. Each view is in `.automod/views/`, and holds only what its module can see: the header's top-level items, kept as shared piece files, and the view lists the runs of items it takes. A run is a row of consecutive items with nothing left out between them, so the views of modules that see the same items share its file. A `#else` gate is split into its two branches, and each view takes the branch its module decides. A gate the view can't decide stays as it is in the view, and the preprocessor decides it, as in the full header. On an 803-module project the views, pieces, and runs total 2.6 MB beside the 1.1 MB full header, and a unit's preprocessing goes from 75 ms to 19 ms. A cold hub run takes about 0.54 s against 0.18 s, since it writes those files; warm runs skip unchanged files. Views are on by default, and `views=off` writes the single header.

## Building only what changed

The header has two parts, in this order: every module's types (typedefs, struct, union and enum definitions, and their forward declarations), then every module's functions and variables. A function of one module can use a struct of another, whatever the order of the modules, and a struct that refers to another by its pointer doesn't wait for it. A generic instance whose source includes a local header of its own, such as a trait's, is kept whole in the code part: that header's expansion defines functions that use the instance's own. Each module writes its public surface to a signature file, `.automod/mods/<name>.pub.sig`, or to a fragment with `fragments=on`. The object for a file depends on the signature files of the modules it sees, which the hub works out from the imports and exports. So:

- An edit that changes only a function's body recompiles that file.
- An edit that changes a public declaration recompiles the files that see it, and no others.

Generics and packages would need one dependency per instance, so the hub hashes each group's signatures into a stamp and depends on the stamp instead. [Stamps](build.md#stamps) has the details.

A hub run that changed nothing stops before it loads a module. Its inputs are the command line and the files on it, the automod binary, the environment variables automod reads (`AUTOMOD_*`, `C_TRAIT_H`, `CC`, `CFLAGS`, `CPPFLAGS`), the C and header files in the project and `automod.conf` (but not the header the run writes), and the C compiler's version. A run whose `--cpp-flags` add include directories (`-I`, `-isystem`, `-iquote`, `-include`) isn't kept, since those headers can be outside the project. A successful run writes `.automod/manifest`, which records those inputs and the size and modification time of each file the run left under `.automod`, plus the header. The next run compares its inputs with the manifest, and skips only when both match. A run that fails removes the manifest, and a skipped run writes the stderr of the run that produced its outputs again. `AUTOMOD_NO_RUN_CACHE=1` turns the check off. On the dispatch project of 200 instances, an unchanged `automod hub` takes about 8 ms, down from about 80 ms.

## The editor

The language server runs the same hub on the unsaved buffers, and writes the same header. On POSIX systems it regenerates in a forked child, so the child's memory goes away with it, and a failure there doesn't take the server down. On Windows it regenerates in the server's own process, and a failure jumps back to the server.

Go-to-definition doesn't read the header. The hub also writes a symbol table, `.automod/mod.h.symbols`, with one line per name: the name, its file, and its line. The server answers from that table, so a definition lands in your source, and never in the generated header. An instance's name answers with its generic's line.

## Two preprocessors

`--cpp=local`, the default, is automod's own preprocessor. It expands macros with hide sets, the standard way to stop a macro from expanding itself, and it evaluates `#if`. It reads your project's headers, and not the system's.

`--cpp=cc` runs the system preprocessor once, as `cc -E -DAUTOMOD_SCAN`, over the module files. `AUTOMOD_SCAN` is defined for that run, and the header puts its body under `#ifndef AUTOMOD_SCAN`, so the scan sees your code and none of automod's own macros.

## The monomorphized build (monomorphize=on, the default)

The build is a second hub run (`monomorphize=on`, the default; `monomorphize=off` skips it) into `.automod/mono/`. Its header has no dispatch macro, and each module's copy names, for each dispatch call, the candidate its argument types select. The copies compile as strict C99: apart from the forms your own code writes, the header and copies have no GNU builtin, `_Generic`, or `__typeof__`, and the hub checks this. The sources, `mod.h`, and the builtin build are unchanged, so editors and the builtin form still see the dispatch calls.

The analyzer's rows give each call's argument types. A call is matched to its token by its callee, its enclosing function, and its order among that callee's calls in the module. A call no instance takes is an error, with no fallback.

The monomorphized run uses the same writers as the builtin build, in `.automod/mono/`: the unity files, the fragments, the instance sources of `templates=source`, the signatures and stamps, and the build files (`deps.mk`, `automod.ninja`, and the rest). Their sources are the copies, and the copies include what they need from the same directory. A unit gets a copy with the monomorphized header.

A function with type parameters of its own, such as `option_map_`, whose own type comes from a function argument, takes its candidates and their types from the types pass, as the builtin dispatch does.

A dispatch call inside a generic body is rewritten per instance: each instance's text is rewritten, after all the instances exist, with the candidates its own argument types select. The build runs the monomorphized pass as a second run of the same command (`AUTOMOD_MONO_STAGE=1`), which reuses the builtin run's types-pass files.

Not supported yet: a dispatch call in a directive, and an operation that dispatches on nothing or whose type arguments come from elsewhere without a tuple. These are refused with an error.

Measured on the dispatch project (20 callers, 200 instances), compiling with one job at `-O0`: plain 2.9 s builtin against 1.6 s monomorphized, unity 2.8 s against 1.1 s, fragments 3.0 s against 1.6 s. With `templates=source` the instance files dominate (12.6 s against 10.7 s), because each instance file still parses the full header. The machine code calls the same functions in both builds. `tests/cases/mono` checks this for each configuration: the program's output, the call targets, the absence of builtins, and the strict C99 compile.

## Renaming and vendoring

`automod rename` is the same machinery pointed at a package. The lexer and the scanner find every name the package declares, and the renamer rewrites those identifiers with a prefix. The copies differ from the originals only in identifiers. The tests check that with clang's AST: the AST of each renamed file must equal the AST of the original with the same renames applied, and the text must differ only where an identifier does.

## Where to look

Start at the banners in `automod.c`:

- `lexer`, for the tokens and the private markers;
- `module model`, for the items the scanner finds;
- `preprocessing`, for `--cpp=local`, the hide sets, and `#if`;
- `templates`, for generics, signatures, and functors;
- `hub mode`, for the header, the gates, and the config macros;
- `build files`, for the make, ninja, cmake, meson, just, and json writers;
- `language server`, for the editor's regeneration and its lookups;
- `renaming` and `vendoring`, for `automod rename` and the vendored copies.
