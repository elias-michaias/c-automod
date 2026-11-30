<p align="center">
  <h1 align="center">c-automod</h1>
  <p align="center">Generate your C headers from your sources, and keep them current as you type.</p>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/implementation-single--file-brightgreen" alt="single file">
  <img src="https://img.shields.io/badge/standard-ISO%20C99-blue" alt="ISO C99">
  <img src="https://img.shields.io/badge/platforms-linux%20%7C%20macOS%20%7C%20windows-lightgrey" alt="linux, macOS, windows">
  <a href="https://github.com/elias-michaias/c-automod/actions/workflows/build.yml"><img src="https://github.com/elias-michaias/c-automod/actions/workflows/build.yml/badge.svg" alt="build status"></a>
  <a href="https://github.com/elias-michaias/c-automod"><img src="https://img.shields.io/github/stars/elias-michaias/c-automod?style=social" alt="GitHub stars"></a>
</p>

<p align="center">
  <a href="#quick-start">Quick Start</a> &bull;
  <a href="#features">Features</a> &bull;
  <a href="doc/README.md">Language Reference</a> &bull;
  <a href="doc/lsp.md">Editor Setup</a> &bull;
  <a href="#examples">Examples</a>
</p>

---

Stop writing headers. `automod` reads your C sources and writes one `mod.h` that declares everything your project exports. Each file says which module it belongs to and what it imports:

```c
#define module math
#define import (vec)
#include "mod.h"

int math_f(void) {
    return math_g() + 1;  /* math_g lives in math_b.c, same module, no import */
}
```

No prototypes, no per-module headers, and no `vec.h` to keep in sync with `vec.c`.

## Quick start

```c
/* vec.c */
#define module vec
#include "mod.h"

struct Vec2 { int x, y; };
int vec2_dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
```

```c
/* app.c */
#define module app
#define import (vec)
#include "mod.h"

int dot_self(Vec2 v) { return vec2_dot(v, v); }
```

```sh
make                          # builds ./automod
./automod hub -o mod.h vec.c app.c
cc -std=c99 -Wpedantic -c vec.c app.c
```

Use the editor integration described in [doc/lsp.md](doc/lsp.md) to regenerate `mod.h` as you type.

## Features

| Feature | Description |
|---------|-------------|
| **Modules without ceremony** | Files in a module share functions and macros with no declarations. An `import` line brings in a module's types, functions, and macros. |
| **No ordering headaches** | Call a function before it's defined, in the same file or another file of the module. automod declares it for you. |
| **Live headers** | `automod lsp` regenerates `mod.h` from unsaved buffers on every change, so the header is current before you save. |
| **Go-to-definition that skips headers** | Jump-to-definition goes to the `.c` file, never into the generated header. clangd still handles everything else. |
| **Macros and doc comments travel** | `#define`s and doc comments reach the files that import them, and compiler errors point at your source. |
| **Typedef modes** | Strict C99 by default. A C11 mode keeps typedef names in the header. |
| **Private by comment** | `// -- private` above a declaration keeps it out of the header. |

## Editor integration

Enable clangd and `automod lsp` for C. Automod starts only in directories that contain an `automod.conf`:

```
out=mod.h
```

Full setup, the go-to-definition behavior, and troubleshooting are in [doc/lsp.md](doc/lsp.md).

## Documentation

| Document | Description |
|----------|-------------|
| [**Language Reference**](doc/README.md) | Typedef modes, cross-file ownership with `fileid`, preprocessing, and the rules |
| [**Editor Setup**](doc/lsp.md) | The language server, `automod.conf`, go-to-definition with clangd, troubleshooting |

## Examples

[`example/`](example/) is a small project with eight modules. Open [`example/c99`](example/c99/) in an editor with clangd and automod enabled to see it in action. [`example/c11`](example/c11/) is the same code in C11 typedef mode.

## Testing

```sh
make check
```

Builds and runs the example in every mode, runs the language server against a scripted client, and checks that known-bad inputs are rejected.
