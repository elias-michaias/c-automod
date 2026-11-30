# Re-export example

A small project for checking `#define export` in an editor. Open this folder with `automod lsp` running, and clangd on the same flags (`compile_flags.txt`).

The modules form a chain:

- `geom` defines `struct Pt` and `geom_dist2`.
- `shapes` imports `geom` and exports it, so a file that imports `shapes` also sees `Pt` and `geom_dist2`.
- `report` imports only `shapes`, and uses `geom_dist2` through that export.
- `stack` is a template. `app` imports it, exports it, and uses `stack(int)`.
- `run` imports `app`, `shapes`, and `report`, and calls everything above.

The project builds and prints `25 1 2 1`:

```
cd tests/cases/export
../../../automod hub geom.c shapes.c report.c stack.c app.c run.c
cc -std=c99 -Wpedantic -Wall -Wextra -I. geom.c shapes.c report.c stack.c app.c run.c -o demo
./demo
```

## Things to try in the editor

- **Go-to-definition** on `geom_dist2` in `report.c` jumps to `geom.c`, though `report.c` never imports `geom`.
- **Remove `shapes` from `run.c`'s import** (`#define import (app, report)`). `struct Seg` is no longer visible in `run.c`, since `report` doesn't export `shapes`, so `main` reports errors.
- **Change `shapes.c`'s export to `#define export ()`.** `report.c` loses `geom_dist2` and `Pt`. `run.c` can no longer use `struct Seg`, because its `Pt` members aren't visible there. `shapes.c` itself is unaffected, since it imports `geom` directly. Changing it back restores everything as you type.
- **Remove `stack` from `app.c`'s export.** `run.c` calls `stack(int)` without importing `stack`, so the hub reports `calls stack(int) but doesn't import it` and writes no header. The editor shows `mod.h not found` for every file in the project until you put the export back, or add `#define import (stack)` to `run.c`.
