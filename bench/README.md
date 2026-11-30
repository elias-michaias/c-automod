# Benchmarks

Two Python 3 scripts time automod on generated projects. They use only the standard library, and they run the `automod` binary at the repo root, so run `make` first.

```sh
python3 bench/hub.py     # the generator: 10, 50, and 200 modules, in three modes
python3 bench/lsp.py     # the language server: startup, edits, go-to-definition
```

Both accept `--sizes 10,50,200`, `--decls 20` (functions per module), `--exe PATH`, and `--json FILE` for the raw results.

- `hub.py` also takes `--repeat 5`, `--modes expand,c11,cpp=cc`, and `--verify`, which compiles every generated file as strict C99 with `-Wpedantic -Werror`.
- `lsp.py` also takes `--edits 50`.

`synth.py` writes the test projects on its own: `python3 bench/synth.py /tmp/proj --files 50`.

## What is measured

- **`hub.py`**: wall time of each `automod hub` run, reported as median and min over `--repeat` runs after one warm-up run. Also the peak memory of the automod process, the header's size, and the cost of `automod help` (startup) and the binary's size.
- **`lsp.py`**: time from process start to the `initialize` reply, the first generation (`initialized`), each unsaved edit (`didChange` until the next reply, which means the header has been written), and go-to-definition. Each definition answer is checked against the file it should point to.

## Method notes

- Timings include process startup and file I/O. They don't include compiling the output.
- Peak memory comes from the child's own `VmHWM` in `/proc`, sampled about every 0.5 ms. On Linux, `ru_maxrss` reports the spawning process's peak, which would overstate the number. Where `/proc` isn't available (macOS, Windows), memory is shown as `n/a`.
- `--cpp=cc` runs `cc -E` as a child process. Its time is counted, its memory isn't.
- The test projects are synthetic. Module `i` imports module `i-1`, each module has a struct, a typedef, and a macro per function, and every fourth function is `// -- private`. Real projects will differ, so use these numbers to compare versions of automod, not to predict a particular project.
- Numbers depend on the machine and on what else it is doing. Compare runs on the same machine, and save them with `--json`. Each run prints the CPU and OS it ran on.
