# Configuration and commands

## automod.conf

Settings go in an `automod.conf` in the project's folder, one `key=value` per line. A `#` starts a comment. The hub, the editor server, and `gen` and `link` all read it.

```
out=mod.h
dispatch=builtin      # NAME_ picks the instance by the argument's type
```

A bad value for a key is an error, and the run stops. An unknown key is reported and ignored. Command-line options override the file: `-o` replaces `out`, and `--typedefs` replaces `typedefs`.

| Key | Values | Default | What it does |
|---|---|---|---|
| `out` | a path | `mod.h` | Where the header is written, relative to the config's folder. The editor server writes it too. |
| `typedefs` | `expand`, `c11`, `forbid` | `expand` | How typedefs reach the header. See [typedef modes](language.md#typedef-modes). |
| `dispatch` | `off`, `c11`, `builtin` | `off` | The dispatch symbols, `NAME_` for a template's functions: `c11` selects with `_Generic`, `builtin` with `__builtin_choose_expr`, and `off` writes none. With either mode, a function with its own type argument reads that argument from the calls, in a first pass of the type analyzer (see [The types pass](internals.md#the-types-pass)). See [Dispatch symbols](language.md#dispatch-symbols). |
| `monomorphize` | `on`, `off` | `on` | The build compiles monomorphized copies in `.automod/mono/`: each generic call is written as the instance it selects, so the copies need no dispatch symbol. It runs whatever `dispatch` is, which only says what the header gives the editor and tools. `off` skips the second run. See [The monomorphized build](internals.md#the-monomorphized-build-monomorphizeon-the-default). |
| `templates` | `inline`, `source` | `inline` | Where instance code goes. See [Layout](#layout). |
| `gen` | a folder name | `gen` | The folder for instance sources when `templates=source`, inside `.automod/`. |
| `fragments` | `off`, `on` | `off` | Where each module's code goes. See [Layout](#layout). |
| `canonicalize` | a list of `auto`, `typeof`, `gnu-expr`; `all`; `none` | `all` | Which lowerings the build does. `auto` rewrites `auto` and `__auto_type` to the types they infer; `typeof` rewrites `typeof(x)` to the type it names; `gnu-expr` lowers GNU statement expressions (`({ ... })`) and expands the macros that hold them. A name in the list turns that lowering on, and the others are off: `canonicalize=auto` does only `auto`. A keyword whose lowering is off stays as written, so the compiler has to read it (the GNU forms need a GNU mode, `-std=gnu11`). An unknown name stops the build. See [Statement expressions](language.md#statement-expressions). |
| `views` | `off`, `on` | `on` | Each module's header is a view of the full header, holding only what the module can see; `mod.h` picks the view. Preprocessing is faster in large projects. `views=off` writes one header, as before. See [One header, many views](internals.md#one-header-many-views). |
| `unity` | `off`, `on` | `off` | Compile module files in groups. See [Unity builds](build.md#unity-builds). |
| `unity_group` | a number; `0` for one unit | `16` | Modules per unity group. |
| `unity_exclude` | comma-separated module names | none | Modules that keep their own file in a unity build. |
| `build` | comma-separated: `make`, `ninja`, `cmake`, `meson`, `just`, `json` | `make` | Which build files the hub writes. See [Build tools](build.md#build-tools). |
| `cc` | a compiler | `cc` | The compiler in the generated ninja and just rules. |
| `cflags` | flags | `-std=gnu11` | The flags in the generated ninja and just rules. |
| `vendor.PREFIX` | a folder | none | A package at the folder, used through copies renamed with PREFIX. One line per package. See [Vendored packages](vendor.md). |
| `vendor.PREFIX.names` | `all` or `modules` | `all` | How the copies of the package at `vendor.PREFIX` are renamed. `all` prefixes every name the package declares; `modules` prefixes only its modules and their names, and keeps its internal symbols. See [Vendored packages](vendor.md#internal-names-namesmodules). |

Every setting is a macro in the header, so code can test it with `#if`. Each key is defined whether or not `automod.conf` sets it, with its default. An enumerated key has one macro per value: `AUTOMOD_CONFIG_DISPATCH_BUILTIN` is `1` when `dispatch=builtin` and `0` otherwise, and the same for `AUTOMOD_CONFIG_DISPATCH_OFF` and `AUTOMOD_CONFIG_DISPATCH_C11`. A string or number key is its value: `AUTOMOD_CONFIG_OUT`, `AUTOMOD_CONFIG_GEN`, `AUTOMOD_CONFIG_CC`, `AUTOMOD_CONFIG_CFLAGS`, `AUTOMOD_CONFIG_UNITY_GROUP`, and `AUTOMOD_CONFIG_UNITY_EXCLUDE` (the list, comma-separated). Each `build=` value is a macro too, `AUTOMOD_CONFIG_BUILD_MAKE` and the rest. A vendored package is `AUTOMOD_CONFIG_VENDOR_PREFIX` with its folder, and `AUTOMOD_CONFIG_VENDOR_PREFIX_NAMES_ALL` and `_NAMES_MODULES`, where PREFIX is the prefix in upper case.

`out` is the one setting that differs between the hub and the editor: the editor server writes the same file, so set it to where your editor expects the header.

## Generated files

The header goes where `out` says: `mod.h` in the project's root by default. Everything else the hub writes goes in `.automod/`, next to the config:

| Path | What | Written when |
|---|---|---|
| `.automod/deps.mk`, `.automod/automod.ninja`, `.automod/automod.cmake`, `.automod/automod.json`, `.automod/automod.just` | build files | per `build=` |
| `.automod/meson/meson.build` | the meson build file | `build=meson` |
| `.automod/mods/<name>.pub.sig`, or `.automod/mods/<name>.h` and `.automod/mods/<name>.code.h` with `fragments=on` | a module's signature, or its types and its code | always |
| `.automod/stamps/<template>.stamp`, `.automod/stamps/package-<NAME>.stamp` | a hash of a template's instances, or a package's modules, for the build's dependencies | when a dependency uses one |
| `.automod/unity/group<k>.c` | the unity groups | `unity=on` |
| `.automod/gen/<name>.c` (or the folder `gen=` names) | instance sources | `templates=source` |
| `.automod/<header name>.symbols`, such as `.automod/mod.h.symbols` | the symbol table the editor reads | from `automod lsp` |
| `.automod/vendor/<PREFIX>/` | vendored copies, with `rename.map` and `from` | per `vendor.PREFIX` |

The hub removes its own files there when they go stale, and leaves a file that doesn't carry its marker alone. Older versions wrote to `.cmod/`, which you can delete.

### Layout

Two settings change where code lives in the output. Neither is a speed setting. They're there for projects that need a particular layout.

- **`templates=inline`** (default) puts each instance's code in the header, so every file that sees an instance compiles its own copy. **`templates=source`** writes each instance as `.automod/gen/<name>.c` and you compile those files once. The default needs no extra build step, and `source` gives one copy of each instance's code, at the cost of more files. Both produce the same program. With `source`, a body edit in a template rebuilds only that template's unit and the instances that changed, not the files that use them: the instances are objects of their own, with external linkage. Each instance's file imports the module its template comes with.
- **`fragments=off`** (default) keeps each module's code in `mod.h`. **`fragments=on`** writes its types to `.automod/mods/<name>.h` and its functions to `.automod/mods/<name>.code.h`, and `mod.h` includes those files. In the functor benchmark, where every file sees every instance, `fragments=on` was about 7% slower. Use it when you want the code of each module in its own file.

## Commands

```
automod hub   [-o out] [-m module] [-i import] [--typedefs=MODE] [--cpp=local|cc] [--cpp-flags=STRING] files...
automod lsp   [-o out] [files...]
automod gen   [-r root] [-o outdir] files...
automod link  [-r root] [-e ext] entry.c files...
automod print file.c
automod rename [--cpp=cc [--cpp-flags=STRING]...] [--keep=NAME] [--keep-file=PATH] -o outdir PREFIX files...|dir...
```

- **`hub`** writes the header from the files, and the build files for `build=`. It's the command you run in a build. Files that don't name a module are skipped with a warning.
- **`lsp`** is the language server, which regenerates the header as you edit. See [Editor](editor.md).
- **`gen`** writes one header per module into `outdir` (`.automod` by default), with a `deps.mk`. This is the older layout, from before `mod.h`: each file includes its own module's header. Templates aren't supported.
- **`link`** prints the object files a program needs when you build from one entry point: the entry's module and every module it reaches through imports. `-e` sets the extension of the printed names.
- **`print`** shows the header that one file produces on its own, without the rest of the project.
- **`rename`** writes copies of a package's files with every name the package declares prefixed with `PREFIX`, plus `outdir/rename.map` listing each old and new name. A folder is taken whole, with its `.c`, `.h`, and `.m` files keeping their relative paths. The copies differ from the originals only in identifiers, so a diff shows exactly what changed. Member names, labels, names the package only uses (such as system functions), and `main` keep their names. A file-scope macro call the renamer can't expand is left as written, and the declaration after it is read. It refuses what it can't place, such as a macro with two unconditional definitions, a prefix that would collide with a name the package already uses, or a local include the package doesn't pass in, and it writes nothing in that case. `--cpp=cc` checks the names a system header declares. Each `--cpp-flags=STRING` is one build configuration, with the flags it's built with (`-D`, `-I`, relative to the directory you run from). For each `.c` file that no other file includes, and that preprocesses under a configuration, a name is kept as written when a system header in that configuration declares it, the file's code uses it, and the package declares it only in other files. The package's own function and variable definitions are never kept, since their symbols would override the system's. A kept name is noted on stderr. `--keep=NAME` (repeatable) leaves that name as written everywhere in the package, and `--keep-file=PATH` (repeatable, a relative path or a basename) copies that file as written, its references included. Use them where a file or a name belongs to the system or another build, such as a backend that uses the system's names. The prefix is the caller's choice, not the package's. Vendoring uses this command, through `vendor=` in `automod.conf`. See [Vendored packages](vendor.md).

### hub options

- **`-o out`** writes the header there, instead of `out` from the config.
- **`--typedefs=expand|c11|forbid`** and **`--cpp=local|cc`** are the typedef mode and the preprocessor, see below. `--typedefs` takes precedence over the config's `typedefs`.
- **`--cpp-flags=STRING`** gives the flags for `--cpp=cc`, such as `-I` and `-D`, so the system preprocessor sees what your build sees.
- **`-m name`** and **`-i name`** rename the keywords `module` and `import`. A project that already uses one of those words can write `#define mod foo` and `#define uses (bar)` instead.

### The preprocessor

`--cpp=local` is the default. It expands macros, `#if`, `defined`, and token pasting itself, and reads your project's headers for their macros. It doesn't read system headers. A macro from one, such as `INT_MAX` in an array size, is unknown to it, so use `--cpp=cc` for those projects. That runs the system's preprocessor once, with the flags in `--cpp-flags`.
