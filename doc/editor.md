# Editor

`automod lsp` is a language server that keeps `mod.h` current while you type. Importers see a new declaration as soon as you write it, without saving, and go-to-definition goes to your `.c` files, never into the generated header. It also reports the module system's own errors. It doesn't do completion or hover: run clangd alongside it for those.

## Setup

1. Build automod (`make` writes `./automod`), and make it available to your editor.
2. Register `automod lsp` as a language server for C, next to clangd.
3. In each project folder, add an `automod.conf` if you want something other than the defaults. The header is written to `mod.h` in the project's folder unless you set `out`:

   ```
   out=mod.h
   ```

4. Give clangd the same `-std` and `-I` flags as your build, for example in a `compile_flags.txt`:

   ```
   -std=gnu11
   -I.
   ```

After the first generation, restart clangd once, so it reads the new `mod.h`.

## Projects

The server finds projects by their `automod.conf` files:

- **A project is a folder with an `automod.conf`.** A file belongs to the nearest folder above it that has one. A monorepo can hold several projects, each with its own `out` and settings, and a folder below a project that has its own config is a project of its own.
- **Without a config, the workspace is the project.** It uses the default settings, which write `mod.h` at the workspace root.
- **Each project's header is written when the editor starts,** and again when one of its files changes. A project's error doesn't stop another project's header.
- **Only module files take part.** A C file with no `#define module` or `#define signature` line is ignored, so an ordinary `.c` file can't break a project.

A project whose build fails writes no header, so its files show `mod.h` not found until the error is fixed. Run `automod hub` in that folder to see the message.

## What the editor shows

**Live headers.** Every change regenerates the header from the open buffers. Templates are included: an edit to a template updates its instances as you type.

**Go-to-definition.** The server answers for every top-level name it generates: functions, types, typedefs, macros, and globals. That includes:

- declarations in plain modules,
- template instances (`vec_int_push` goes to the template's `vec_push`),
- functor instances (`IntSet_insert` goes to the functor's `Set_insert`, and an alias such as `#define IntSet Set(IntOrd)` goes to its own line),
- names of a module that satisfies a signature (`IntOrd_compare` goes to the module that defines it),
- a template's operation, called with its types (`vec_push(int)` goes to the template's `vec_push`), and its dispatch symbol (`vec_push_` goes there too),
- the macros a template generates: the template's name (`vec(int)` goes to `#define template vec` in the module's file), a constructor's macro (`vec_new(int)` goes to `vec_new(T)(void)`), and a function's own curried macro (`option_map(int, float)` goes to `option(U) option_map(T, U)(...)`), and
- `fileid` modules.

Fields and local variables are clangd's, not automod's.

**Diagnostics.** The module system's errors appear as diagnostics from `automod`, on the line that's wrong:

- **A signature assertion that doesn't match**, such as `#define module IntOrd: Ordered`. The error is on the assertion line: `IntOrd does not define 'IntOrd_compare' (required by Ordered)`, or `'IntOrd_compare' does not match Ordered`, with the two declarations.
- **A functor applied to a module that doesn't satisfy its signature**, such as `Set(Other)`. The error is on the application line: `Other does not define 'Other_compare' (required by Ordered)`.
- **A functor whose output doesn't match its result signature**, such as `#define module Set2, (O: Ordered): SetS`. The error is on the functor's own line: `Set2 does not define the type 'Set2_t' (required by SetS)`.

Diagnostics come from the same build that writes the header, so they update on every change and clear when the error is fixed. A project stops at its first error, so each project shows one error at a time. Fix it, and the next one appears.

## Writing templates and functors for the editor

clangd reads each file on its own, so a file has to be readable without the build's settings.

- **Put the parameter list after a comma**, `#define template vec, (T: type)`, inside the module `vec`, as every template does. An editor's preprocessor reads that form inside the header's `#if` gates.
- **Give a template's parameters a default in a private region**, as `vec` does with `#define T int`. Every instance replaces it, so the default is only for the editor. A private default can also describe any struct or union with the fields a function needs, such as `x` and `y`.
- **A functor's parameter names are declared for its own file.** The body of `Set` reads `O_t` and `O_compare` with no placeholders.

## Limits

- **Doc comments don't reach importers.** A declaration in `mod.h` has no comment, so hover in an importing file can't show what a function's comment says. Declarations, macros, and types do come through.
- **Completion and hover come from clangd.**
- **Errors show one at a time per project.**

## Troubleshooting

- **Definition goes into `mod.h`.** Check that both servers are attached to the buffer, and that your editor asks clangd first and automod's server for names it knows. Restart clangd. If the answer is wrong with automod turned off, the problem is clangd's.
- **`mod.h` isn't updating.** Look at the server's log. `header generation failed` means the build stopped, usually at a typedef or ownership error printed just before it.
- **A declaration is missing from `mod.h`.** Check that it isn't in a `// -- private` region, that a macro it uses is expanded (use `--cpp=cc` for system macros), and whether it's a type used by value across files of one module (see [Ownership](language.md#using-types-across-files-of-one-module)).
- **`mod.h` not found.** The project's build is failing. Run `automod hub` in its folder for the message.
- **`mod.h` not found, after the header was written.** clangd keeps a missing include for a file that was open before its header existed, and restarting clangd fixes it. Editing the file, or reopening it, also clears it.

## Reporting a problem

If go-to-definition breaks, open an issue at https://github.com/elias-michaias/c-automod/issues. Include your editor and its client setup, the server's log, a minimal set of files that shows the problem, what you expected, and whether it still happens with automod turned off.
