# automod

**Stop writing headers.** automod reads your C sources and writes one `mod.h` that declares everything the project exports. Each file says what module it belongs to and what it imports:

```c
#define module math
#define import (vec)
#include "mod.h"

int math_f(void) {
    return math_g() + 1;  /* math_g is in math_b.c, same module, no import */
}
```

No prototypes, no per-module headers, no `vec.h` to keep in sync with `vec.c`.

## Why it's fun

- **Modules without ceremony.** Files in a module see each other's functions and macros with no declarations. Importers get the module's types, functions, and macros with one `import` line.
- **The editor knows what you're typing.** `automod lsp` regenerates `mod.h` from your unsaved buffers on every keystroke, so a new function is visible to the rest of the project before you save.
- **Go-to-definition that skips headers.** Jump-to-definition goes to the `.c` file, never into the generated header. clangd still does everything else.
- **Macros and doc comments travel.** `#define`s, doc comments, and `// -- private` all behave the way you'd expect, and compiler errors point at your source, not the header.
- **Plain C.** The tool is ISO C99 and builds with `-Wpedantic -Werror`. Output is C99 by default, and C11 typedef mode is one flag away.

## Try it

```sh
make            # build ./automod
make check      # build and run the example in every mode, plus the LSP and negative tests
```

`example/` is a small project with eight modules. Open `example/c99` in an editor with clangd and automod enabled to see it in action.

## Learn more

- [`doc/README.md`](doc/README.md): typedef modes, cross-file ownership, preprocessing, and the rules.
- [`doc/lsp.md`](doc/lsp.md): the language server, `automod.conf`, go-to-definition with clangd, and troubleshooting.
