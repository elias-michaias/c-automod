# The language server

`automod lsp` regenerates `mod.h` from your unsaved buffers. Every change in the editor rewrites the header, so importers see new declarations while you type, without saving. That includes edits to a template: its instances update as you type. It also answers go-to-definition for top-level names (functions, types, macros, typedefs, globals), and reports the module system's own errors as diagnostics (see [Diagnostics](#diagnostics)). It does not do completion or hover; pair it with clangd for those.

## Small and fast

The server is not a separate program. `automod lsp` is the generator's own executable, about 97 KB on Linux x86-64 with `-O2`. It links only against libc, with no runtime or daemon, so it starts in about a millisecond and is cheap to leave running.

Each edit regenerates the whole header from the open buffers, and the server finishes that before it answers the next request. On the test machine (AMD Ryzen 5 3600, Linux), a 50-module project (4,600 lines) regenerates in about 15 ms and a 200-module project (18,400 lines) in about 60 ms. Go-to-definition answers in under a millisecond at both sizes. [`bench/`](../bench/README.md) has the scripts behind these numbers, so you can measure your own project.

## Configuration

`automod.conf` in the project's folder (read by the server and by `automod hub`, `gen`, and `link`). It is `key=value` per line, with `#` for comments:

```
out=mod.h
typedefs=c11  # the header repeats identical typedefs
```

`out` defaults to `.cmod/mod.h` and is used by `hub` when `-o` is absent. `typedefs` defaults to `expand`. `dispatch` is `off` (the default), `c11`, or `builtin`, and sets the forwarding macros for templates (see [README](README.md)). `templates` is `inline` (the default) or `source`, and sets how template instances are built (see [Building templates](README.md#building-templates)). `gen` names the folder for instance sources in `source` mode, next to the header, and defaults to `gen`. `fragments` is `off` (the default), which keeps each module's code in `mod.h`, or `on`, which writes it to `mods/<name>.h` (see [Fragments](README.md#fragments)). `unity` is `off` (the default) or `on`, which compiles the module files in `unity/group<k>.c` (see [Unity builds](README.md#unity-builds)); `unity_group` sets how many modules go in each unit, and `unity_exclude` lists modules that stay separate. `build` is a comma-separated list of the build files to write: `make` (the default, `deps.mk`), `ninja`, `cmake`, `meson`, `bazel`, `just`, or `json` (see [Build tools](build.md#build-tools)). `cc` and `cflags` set the compiler and flags of the ninja rule. Command-line options override the file.

The server regenerates the header from the templates, the same as `automod hub` does. Instances live in the header, so it writes no instance sources, and it removes the ones an older run left behind.

## Running it

Start `automod lsp` with the editor's workspace open. The server finds projects by their `automod.conf` files:

- **A project is a folder with an `automod.conf`.** Each file belongs to the nearest folder above it that has one, so a monorepo can hold many projects, each with its own `out`, settings, and header. Folders below a project that have their own `automod.conf` are projects of their own.
- **Without a config, the workspace is the project.** A file with no `automod.conf` above it belongs to the workspace root, with the defaults.
- **Each project gets its header when the editor starts,** and again when one of its files changes. Only that project is rebuilt, so one project's errors don't stop another's header.
- **Only module files take part.** A C file with no `#define module` or `#define signature` line is ignored, so an ordinary `.c` file with syntax the generator doesn't read can't break its project.
- **`-o` overrides every project's `out`.**

A project whose build fails writes no header, so its files show `mod.h` not found until the error is fixed. Run `automod hub` in that folder to see the message.

clangd needs the same `-std` and `-I` flags as your build, for example in `compile_flags.txt`. After the first generation, restart clangd once so it reads the new `mod.h`.

## Templates and functors in an editor

Write a template's module line in the comma form, `#define module vec, (T: type)`, and a functor's as `#define module Set, (O: Ordered): SetS`. Clangd and clang read the header the same way as the compiler, and the call form, `vec(T: type)`, breaks the header's `#if` gates when a file is read on its own. `tests/clang.sh` checks that the comma form parses and that dispatch leaves a template's own definitions alone.

A template's placeholder types go in a `// -- private` region, as `vec` does with `T`. A functor's parameter names (`O_t`, `O_compare`) are declared by the header for the functor's own file, so its body reads with nothing extra.

## Diagnostics

The module system's errors appear in the editor as diagnostics from `automod`, on the line that's wrong:

- **A signature assertion that doesn't match** (`#define module IntOrd: Ordered`): the error is on the assertion line, for example "IntOrd does not define 'IntOrd_compare' (required by Ordered)", or "'IntOrd_compare' does not match Ordered" with the two declarations.
- **A functor applied to a module that doesn't satisfy its signature** (`Set(Other)`): the error is on the application line, for example "Other does not define 'Other_compare' (required by Ordered)".
- **A functor whose output doesn't match its result signature** (`#define module Set2, (O: Ordered): SetS`): the error is on the functor's own assertion line, for example "Set2 does not define the type 'Set2_t' (required by SetS)".

Diagnostics come from the same build that writes the header, so they update on every change, and they clear when the error is fixed. A project's build stops at its first error, so one error at a time is shown per project: fix it and the next one appears. Failing builds write no header, so the files of that project show `mod.h` not found until the error is fixed.

## Go-to-definition

`automod lsp` answers go-to-definition for every top-level name the generator knows: functions, types, typedefs, macros, and globals, in plain modules, template instances (`vec_int_push` points at the template's `vec_push`), functor instances (`IntSet_insert` points at the functor's `Set_insert`, and an alias such as `#define IntSet Set(IntOrd)` points at its own line), signature-satisfying names (`IntOrd_compare` points at the module that defines it), dispatch forwarding names (`vec_push` points at the template's operation), and `fileid` modules. These are tested in `tests/lsp_features_check.py`. Trait calls from c-trait (`$(...)`) aren't generator names, so they aren't answered.

Go-to-definition can land in `mod.h`, because clangd answers with the declaration it sees there. There are two ways to avoid that, and they combine well:

- Use `automod lsp`'s answer for top-level names. It points at the `.c` file, never at the header.
- Ask clangd first, and map any answer inside `mod.h` back to the source. Each declaration in `mod.h` has a `#line` directive that gives its source file and line, so the position maps to a source line. Check that the identifier at that line is the word under the cursor. If it isn't, clangd is looking at an older header, so drop that answer and use automod's.

Fields and locals come from clangd. automod's symbol table has top-level names only, so without clangd those get no answer.

If go-to-definition goes wrong, turn automod off in your editor and compare with clangd alone. If clangd gives the same answer, the problem is in clangd.

## Troubleshooting

- **Definition lands in `mod.h`:** check that both servers are attached to the buffer, and that your editor's go-to-definition asks clangd first. Restart clangd. If it still happens with automod off, the problem is clangd's.
- **`mod.h` isn't updating:** check the server's log output in your editor. `header generation failed` means regeneration stopped, usually at a typedef or ownership error printed just before it.
- **A declaration is missing from `mod.h`:** check that it isn't `// -- private`, that its macro is expanded (`--cpp=cc` for system macros), and whether it's a by-value cross-file type.

## Reporting a problem

If go-to-definition is breaking, open an issue at https://github.com/elias-michaias/c-automod/issues. Include your editor and its LSP client setup, the server's log, a minimal set of files that shows the problem, what you expected, and whether it still happens with automod turned off.
