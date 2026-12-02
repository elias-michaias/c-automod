# Type analyzer

`decls.c` is a C type analyzer for preprocessed C. It reads `clang -E` output and prints one row per declaration and
per expression in a function body:

    file  line  column  kind  name  type

Its types are the ones clang gives: typedefs resolved, layout from x86-64 LP64, and the implicit conversions clang
inserts (lvalue-to-rvalue, array and function decay, integer promotions, the usual arithmetic conversions, the
pointer and `?:` composite rules, vector splats and lane comparisons, and the atomic and vector builtins). A body
the analyzer doesn't type is skipped whole, and reported with `DECLS_TRACE=1`.

The oracle is clang's own AST (`clang -Xclang -ast-dump=json -fsyntax-only`), read by `canon.py`.

- `compare.py [clang args] file.c` compares the two row sets. A row is exact when its column matches clang's; rows
  whose column is unknown (a macro touched the line) are matched without it. Rows that differ only in a macro's
  spelling are counted in their own buckets. `COMPARE_KINDS=decls` compares declarations only.
- `cases.sh` runs `compare.py` on every file in `cases/`. Each case must match with no skipped body.
- `corpus.sh` runs `compare.py` on translation units from the libraries in `doc/vendor.md`, found under `$LIBS`
  (default `/tmp/libs`), including their SIMD intrinsic headers.
- `gen_builtins.py` writes `builtins.inc`: the prototypes of clang's builtins with fixed signatures, which the
  analyzer parses before its input. It reads them from clang's own declarations. Rerun it when clang changes. The
  builtins clang types by their call (`__builtin_elementwise_*`, `__builtin_shufflevector`, the atomics, the
  varargs) are typed in `decls.c`.

The analyzer builds with `cc -std=c99 -Wpedantic -Wall -Wextra -Werror -O2 tests/types/decls.c`. Needs clang on PATH
for the comparisons; the analyzer itself needs only the preprocessed text.
