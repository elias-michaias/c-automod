# How it works

automod is a module system for C in one C99 file, `automod.c`. You write C files, each with a few extra `#define` lines, and automod writes one header, `mod.h`, and some build files. It doesn't compile your code, and doesn't change your sources. Besides the header and the build files, it writes only what you ask it to: instance sources with `templates=source`, unity groups, and vendored copies.

The trick is that it gets most of its work from C's own preprocessor, and from C's rules about names and types. This page explains the pieces in the order a run uses them, and the C limitation each one works around. The source is in `automod.c`, and its sections are marked with banners such as `---------- lexer ----------`.

## The pipeline

1. **Lex.** Each module file becomes a stream of tokens: identifiers, numbers, strings, punctuation, and one token for each whole preprocessor line, with its continuations. The lexer also reads the `// -- private` comments, and marks the declaration that follows.
2. **Scan.** A small scanner splits each file into top-level items: functions, typedefs, structs, macros, and variables. It tracks brackets, and tells the kinds of item apart by the token before the `{` or the `=`. It doesn't parse expressions, and it doesn't parse types. The source calls this "a lexer with a small parser, not a C compiler".
3. **Resolve.** The hub reads the `module`, `import`, and `export` lines and works out the module graph. For each file it works out what the file can see, creates template instances, and checks signatures against the items the scanner found.
4. **Emit.** One header, `mod.h`, declares everything the modules export. Each module is wrapped in a preprocessor gate that's true only for the files that can see it. The build files and the signatures go in `.automod/`.

## The C limitations, and what automod does about them

| C doesn't have | What automod does |
|---|---|
| Modules. Headers are textual, and the include order matters. | One header holds every module. Each file sees its own part, chosen by `#if` gates. |
| Generics. | The template's tokens are copied, with the arguments substituted. The C preprocessor names each instance by token pasting. |
| Type inference. | Each instance is named where it's called, by the types the call names. |
| Namespaces. Every name is global. | Each module's names carry its prefix. A template's names are renamed for each instance. |
| A way to test which module a file is, or what it imports. | Macro existence. `CMOD_EQ` is true when a macro with a given name is defined. |
| Prototypes, or the knowledge of what's declared where. | The header declares every public name, so no prototypes are needed. |

## Generics without a parser

A template is a type constructor, declared inside a module by its head, `struct vec(T)`, in the file of module `vec`. It isn't a unit of its own: the module is the only unit that's imported as a namespace, and the template is a type inside it. automod doesn't parse its body. A call such as `vec(int)` makes an instance, and the instance is the template's tokens, copied, with three rewrites:

- a parameter, such as `T`, becomes its argument, `int`;
- a name the template declares is renamed with the instance's prefix, so `vec_push` becomes `vec_push_int`, and `struct vec(T)` becomes `struct vec_int`;
- the template's private defaults are dropped. A module's other declarations go to the module's own unit, which the build compiles.

A declaration goes to the template when it uses the template's parameter, or a name that a template declaration uses. A `#define` whose body uses the parameter, such as `#define For vec(T)`, is one of those names: when a file has one, all its declarations go to the template, since automod can't see what a macro expands to.

Here is the instance the quickstart's `vec` makes for `int`, as the hub writes it into `mod.h` (trimmed):

```c
struct vec_int { int *items; int len, cap; };

static inline int vec_push_int(struct vec_int *v, int x) {
    ...
}
```

Why there's no parser:

- **The template doesn't need to be valid C on its own.** `T` is a placeholder, so the text only becomes C after the substitution. Token substitution doesn't care. A parser would have to know that `T` is a type, and it isn't one until the instance.
- **It's fast.** An instance is one pass over the template's tokens. Nothing is parsed twice, and no tree is built.
- **The C compiler checks the result.** The instance is ordinary C, so the compiler checks it. The `#line` directives make its errors point at the template, which is what you edit.
- **Only what's called is made.** A template with no calls produces no code.

The costs are real. A template's type must start with the template's name, because that prefix is how an instance renames it, and the hub refuses a template whose type doesn't. A function takes the instance's arguments after its own name, so it needs no template name. The parameters are types only. A template's body is checked only when an instance of it is compiled.

The names come from two places. The scanner finds the names the template declares, and the C preprocessor makes the call `vec(int)` turn into `vec_int`. automod writes that macro into the header:

```c
#define vec(T) vec_##T
```

So automod copies the code, and the preprocessor names it. Neither one knows the types.

## Associated functions

`vec_push` is an associated function of `vec`, and it's an ordinary declared name, renamed for each instance by adding the arguments: `vec_push_int`, `vec_push_double`. Its head names its type, `vec_push(T)`, so the hub writes a macro that picks the instance from the name the call gives: `#define vec_push(T) vec_##T##_push`.

C has no type inference, so a call can't pick an instance from the types of its arguments by itself. A call names its type, `vec_push(int)(&nums, 3)`. With `dispatch=c11` or `builtin`, automod also writes the dispatch symbol `vec_push_`: a macro that compares the type of each argument of the template's type with the instances', in argument order, and calls the one that matches, with `_Generic` or `__builtin_choose_expr`. A type no instance has ends in `automod_no_instance`, which the program doesn't link.

## The types pass

A function whose own type argument comes from the call, such as `option_map(T, U)`, can't be chosen by the argument types of its owner alone: the copy depends on `U`, which only the call's other argument fixes. So with dispatch on, the hub reads those types with its type analyzer, `types/decls.c`, which reads preprocessed C and types its expressions the way clang does.

The hub starts a child before its own build (a fork on POSIX; on Windows the same command, run again). The child builds the project up to the header, and writes the header to `.automod/types/mod.h` without dispatch symbols, but with a declaration of each symbol. Then it types the project's code in one pass, which repeats while it asks for an instance:

1. The instances the requests name that the header doesn't have are declared in `.automod/types/synth.h`: each one's struct, and the signatures of its template's dispatch functions, with the template's parameters replaced by the arguments. Each declared function is a candidate of its dispatch symbol, so a call to it has its return type at once.
2. Each manual function is probed per owner instance: a probe declares the function's parameters, with the owner's arguments and placeholders for its own type arguments, and the analyzer types the probe. The probes are built for the owners the header has and the ones the requests name.
3. The bodies of the instances the header has are typed in one file, and the body of each instance the requests name is typed as a unit of its own: the instance's text, made from its template, with the instances its types name asked for. Each caller file is copied and analyzed the same way. Every unit includes `synth.h`, so its calls have types from the declarations.
4. Each unit's `CallArg` rows, the calls to the dispatch symbols, are matched to the probes, and a call to a plain dispatch symbol asks for its instance. A call the analyzer can't type yet, because its instance isn't declared, is pending.

A pass repeats while it asks for an instance, so each unit is typed again with the declarations of the instances it asked for. The child writes the tuples to `.automod/types/tuples.txt`, with the instances the dispatch calls need as `@inst` lines: the calling file's call names a type, and an instance body's call names the instance that owns the body. The parent reads them as explicit tuples, so their copies are made like any other, and the dispatch symbol selects among them.

The analyzer starts each run with the compiler's builtin functions, which it knows as declarations. It declares only the ones a unit names, so a run costs a few milliseconds rather than the 26 it cost when every declaration was parsed each time.

The units don't read the whole header. The types pass writes `decls.h` next to `mod.h`: the same header with each function body replaced by its prototype, and without comments or `#line` directives. A unit reads `decls.h`, so an edit to a body, or to a comment, doesn't change what the callers read. Only the bodies unit, which types the instances' bodies, reads `mod.h`.

Each unit's declarations are cached in `.automod/types/cache/`, one file per unit and key, named by the unit (`c0-<key>.rows`, `bodies-<key>.rows`). The key is a hash of everything the analyzer reads: the unit's text and its file name, the header it reads and the round's declarations, the headers beside the unit, the dispatch table and the dispatch names, and the hub itself. A hit writes the rows the analyzer wrote for that key, so a rebuild that changes nothing the units read skips their analysis. A failed run isn't cached, and the cache starts over once it holds more than 400 results. On a dispatch project of 60 instances, a repeated `automod hub` takes 28 ms, down from 325 ms.

The analyzer reads preprocessed text, and automod makes that text itself, with its own preprocessor, the same one that reads the module files. A unit's project headers are expanded with their declarations, and `#line` directives and the header's own gates are followed the way the compiler would. The compiler's preprocessor is run only when that text isn't enough: when the analyzer leaves a name unresolved or skips a body, the unit is preprocessed by the system's preprocessor instead. Conditions that test module names, `CMOD_EQ` and `CMOD_HAS`, are decided directly, since their definitions would expand the import list once for every module they test. `AUTOMOD_CHECK_LOCAL=1` analyzes every unit both ways and reports the units whose rows differ, and `AUTOMOD_STATS=1` reports the units that fell back.

A unit's analysis writes the rows of its calls only: the declaration rows (typedefs, functions, parameters) are read for the probes, and a unit's own declarations are typed without being printed, which keeps a unit's rows small. A file the analyzer lexes is lexed once per text, however many units include it. The units of a round are independent, so the round first analyzes its instance units and caller units in parallel, one worker process for each CPU up to eight, each caching its rows; the round's passes then read them from the cache, and a unit a worker failed on is analyzed by the pass, which reports the failure.

A round closes when its last pass asks for nothing new and leaves no pending call and no skipped body, and then the parent stops. A manual function's call is the exception: its result has the type of its copy, which the round writes as a tuple, so a call to a manual function whose copy is new is pending until another round, which probes the copy. The types pass runs a second build of the project, which is why a dispatch project takes longer to build. It runs when dispatch is on, or when the build is monomorphized (the default). It runs on every system: each round is a forked child on POSIX, and on Windows, which has no fork, the same command run again, told by the environment which round it is (its stderr goes to `.automod/types/child.err`, which the parent shows if the round fails).

## Functors: composition by substitution

A functor is a parametric module, with a signature parameter: `#define module Set, (O: Ordered)`. Applying it, `Set(IntOrd)`, is the same operation as a template call, with a difference: the argument is a module, not a type.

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

Because these are real macros, the same lines work in an editor. clangd, or any C preprocessor, reads `#define import (even, odd)` as an ordinary macro that nothing uses. A template is therefore valid C to the editor as well, with the default `#define T int` in its private region, so the editor can parse and check the file.

`package(NAME)` in an import list is a marker token. In a project with vendored packages, the header defines `package(P)` as `CMOD_PKG_P`, and each module of the package tests that one marker. A whole package is one test, however many modules it has.

## One header, many views

The header is one file, so every translation unit reads the same text, and the gates decide what each one gets. A file that imports `odd` gets `odd`'s declarations, and a file that imports nothing sees only its own module. The compiler never sees a declaration the file can't use, so a missing import is an error at the call site, which is the place to fix it.

The header also keeps each module's code once. Each module has a `CMOD_PUB_<name>` guard, so a module is defined once per translation unit even when several gates are true.

With `views=on`, `mod.h` becomes a small file that picks the module's view with `#define module`. Each view is in `.automod/views/`, and holds only what its module can see: the header's top-level items, kept as shared piece files, and the view lists the runs of items it takes. A run is a row of consecutive items with nothing left out between them, so the views of modules that see the same items share its file. A `#else` gate is split into its two branches, and each view takes the branch its module decides. A gate the view can't decide stays as it is in the view, and the preprocessor decides it, as in the full header. On an 803-module project the views, pieces, and runs total 2.6 MB beside the 1.1 MB full header, and a unit's preprocessing goes from 75 ms to 19 ms. A cold hub run takes about 0.54 s against 0.18 s, since it writes those files; warm runs skip unchanged files. Views are on by default, and `views=off` writes the single header.

## Building only what changed

The header has two parts, in this order: every module's types (typedefs, struct, union and enum definitions, and their forward declarations), then every module's functions and variables. A function of one module can use a struct of another, whatever the order of the modules, and a struct that refers to another by its pointer doesn't wait for it. A template instance whose source includes a local header of its own, such as a trait's, is kept whole in the code part: that header's expansion defines functions that use the instance's own. Each module writes its public surface to a signature file, `.automod/mods/<name>.pub.sig`, or to a fragment with `fragments=on`. The object for a file depends on the signature files of the modules it sees, which the hub works out from the imports and exports. So:

- An edit that changes only a function's body recompiles that file.
- An edit that changes a public declaration recompiles the files that see it, and no others.

Templates and packages would need one dependency per instance, so the hub hashes each group's signatures into a stamp and depends on the stamp instead. [Stamps](build.md#stamps) has the details.

A hub run that changed nothing stops before it loads a module. Its inputs are the command line and the files on it, the automod binary, the environment variables automod reads (`AUTOMOD_*`, `C_TRAIT_H`, `CC`, `CFLAGS`, `CPPFLAGS`), the C and header files in the project and `automod.conf` (but not the header the run writes), and the C compiler's version. A run whose `--cpp-flags` add include directories (`-I`, `-isystem`, `-iquote`, `-include`) isn't kept, since those headers can be outside the project. A successful run writes `.automod/manifest`, which records those inputs and the size and modification time of each file the run left under `.automod`, plus the header. The next run compares its inputs with the manifest, and skips only when both match. A run that fails removes the manifest, and a skipped run writes the stderr of the run that produced its outputs again. `AUTOMOD_NO_RUN_CACHE=1` turns the check off. On the dispatch project of 200 instances, an unchanged `automod hub` takes about 8 ms, down from about 80 ms.

## The editor

The language server runs the same hub on the unsaved buffers, and writes the same header. On POSIX systems it regenerates in a forked child, so the child's memory goes away with it, and a failure there doesn't take the server down. On Windows it regenerates in the server's own process, and a failure jumps back to the server.

Go-to-definition doesn't read the header. The hub also writes a symbol table, `.automod/mod.h.symbols`, with one line per name: the name, its file, and its line. The server answers from that table, so a definition lands in your source, and never in the generated header. An instance's name answers with the template's line, because the table records the template.

## Two preprocessors

`--cpp=local`, the default, is automod's own preprocessor. It expands macros with hide sets, the standard way to stop a macro from expanding itself, and it evaluates `#if`. It reads your project's headers, and not the system's.

`--cpp=cc` runs the system preprocessor once, as `cc -E -DAUTOMOD_SCAN`, over the module files. `AUTOMOD_SCAN` is defined for that run, and the header puts its body under `#ifndef AUTOMOD_SCAN`, so the scan sees your code and none of automod's own macros.

## The monomorphized build (monomorphize=on, the default)

The build is a second hub run (`monomorphize=on`, the default; `monomorphize=off` skips it) into `.automod/mono/`. Its header has no dispatch macro, and each module's copy names, for each dispatch call, the candidate its argument types select. The copies compile as strict C99, and the header and copies have no GNU builtin, `_Generic`, or `__typeof__`; the hub checks this and fails otherwise. The sources, `mod.h`, and the builtin build are unchanged, so editors and the builtin form still see the dispatch calls.

The analyzer's rows give each call's argument types. A call is matched to its token by its callee, its enclosing function, and its order among that callee's calls in the module. A call no instance takes is an error, with no fallback.

The monomorphized run uses the same writers as the builtin build, in `.automod/mono/`: the unity files, the fragments, the instance sources of `templates=source`, the signatures and stamps, and the build files (`deps.mk`, `automod.ninja`, and the rest). Their sources are the copies, and the copies include what they need from the same directory. A template's unit (the file its members compile from) gets a copy with the monomorphized header.

An operation whose copies are the explicit tuples (a manual function, such as `option_map_`, whose own type argument comes from a function argument) takes its candidates and their types from those tuples, as the builtin dispatch does.

A dispatch call inside a template body is rewritten per instance: each instance's text is rewritten, after all the instances exist, with the candidates its own argument types select. The build runs the monomorphized pass as a second run of the same command (`AUTOMOD_MONO_STAGE=1`), which reuses the builtin run's types-pass files.

Not supported yet: a dispatch call in a directive, and an operation that dispatches on nothing or whose type arguments come from elsewhere without a tuple. These are refused with an error.

Measured on the dispatch project (20 callers, 200 instances), compiling with one job at `-O0`: plain 2.9 s builtin against 1.6 s monomorphized, unity 2.8 s against 1.1 s, fragments 3.0 s against 1.6 s. With `templates=source` the instance files dominate (12.6 s against 10.7 s), because each instance file still parses the full header. The machine code calls the same functions in both builds. `tests/cases/mono` checks this for each configuration: the program's output, the call targets, the absence of builtins, and the strict C99 compile.

## Renaming and vendoring

`automod rename` is the same machinery pointed at a package. The lexer and the scanner find every name the package declares, and the renamer rewrites those identifiers with a prefix. The copies differ from the originals only in identifiers. The tests check that with clang's AST: the AST of each renamed file must equal the AST of the original with the same renames applied, and the text must differ only where an identifier does.

## Where to look

Start at the banners in `automod.c`:

- `lexer`, for the tokens and the private markers;
- `module model`, for the items the scanner finds;
- `preprocessing`, for `--cpp=local`, the hide sets, and `#if`;
- `templates`, for type constructors, signatures, and functors;
- `hub mode`, for the header, the gates, and the config macros;
- `build files`, for the make, ninja, cmake, meson, just, and json writers;
- `language server`, for the editor's regeneration and its lookups;
- `renaming` and `vendoring`, for `automod rename` and the vendored copies.
