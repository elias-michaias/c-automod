# Benchmarks

Four Python 3 scripts time automod on generated projects and report the results. They use only the standard library, and they run the `automod` binary at the repo root, so run `make` first.

```sh
python3 bench/features.py                 # every feature, at 10 and 50: time, memory, header, C compile
python3 bench/features.py --sizes 10,50,200 --lsp --json run.json
python3 bench/report.py run.json          # Markdown; with two runs, the second is compared to the first
python3 bench/hub.py                      # plain modules: wall time per mode, header size, --verify
python3 bench/lsp.py                      # plain modules in the language server: edits, go-to-definition
```

`make test-bench` runs `features.py` and `report.py` at a tiny size, so they stay working. It's part of `make check`.

## features.py: what each scenario builds

Every scenario takes a size N, the main count, and writes a project into a temporary directory.

| scenario | what it builds | N is |
|---|---|---|
| `plain` | modules that each import the one before, as `synth.py` writes them | modules |
| `templates` | one template `tpl(t: type)`, with N instances used from about N/10 files | instances |
| `functors` | one functor `Set(O: Ordered): SetS`, applied N times, each argument a module with `Ordered` | applications |
| `signatures` | N modules that each assert one signature with 5 functions | modules |
| `dispatch` | one template with 5 operations and N instances, `dispatch=builtin` | instances |

Each scenario measures:

- **hub**: wall time of `automod hub`, the median and min over `--repeat` runs after a warm-up.
- **peak**: the automod process's peak resident memory, sampled about every 0.5 ms.
- **header**: the size of the generated `mod.h`.
- **compile**: `cc -std=gnu11 -O0 -c` of every file that isn't a template or a signature, summed. This is the cost of header-only instances, since each file that sees an instance compiles its own copy. A compile failure stops the run, so a passing run is also a correctness check.
- **lsp edit** (templates, with `--lsp`): an unsaved template edit, from `didChange` to the reply that means the header is written.
- **per instance**: compile time and header bytes divided by the instance count, in `report.py`.

Options: `--sizes`, `--scenarios`, `--repeat`, `--no-compile` (skips the compile step), `--cc`, `--lsp`, `--edits`, `--label` (names the run in reports; the default is the git commit), `--json`, `--exe`.

## report.py

`report.py` takes one or more JSON files from `features.py`. The first is the baseline. Each later run's values show their change from the baseline in parentheses, where positive means slower or bigger. Runs record their machine, and numbers compare well only on the same one.

```sh
python3 bench/report.py base.json new.json --out bench/REPORT.md
```

`bench/REPORT.md` is the comparison of the commit before dispatch on any argument against the change that added it, with the raw results in `bench/results/`.

## hub.py and lsp.py: plain modules

These two predate `features.py` and are kept for their particular checks.

- **`hub.py`** runs the generator in three modes, `expand`, `c11`, and `cpp=cc`, with `--modes`, `--repeat`, and `--verify`. `--verify` compiles every generated file as strict C99 with `-Wpedantic -Werror`.
- **`lsp.py`** times the language server: startup, the first generation, each unsaved edit (`--edits`), and go-to-definition. Each definition answer is checked against the file it should point to.

Both accept `--sizes`, `--decls` (functions per module), `--exe`, and `--json`.

`synth.py` writes the plain test projects on its own: `python3 bench/synth.py /tmp/proj --files 50`.

## What the first report shows

Compared with the commit before the dispatch change, the change costs nothing measurable: plain modules, templates, functors, and signatures are within noise, and the dispatch header grows by about 0.4% at 50 instances, from the extra `const` associations.

The report also shows a scaling problem. Plain modules and signatures grow about linearly with N. Anything with instances grows faster, and the hub time for functors goes from 26 ms at N=50 to 494 ms at N=200, about 19 times the cost for 4 times the size. Templates and dispatch behave the same way at a smaller scale. The likely cause is that the gate and dependency code in `run_hub` checks every instance against every module, and each check re-lexes a module's text. That's a hypothesis from the numbers, not a profile.

## Method notes

- Timings include process startup and file I/O. Compile time is reported separately.
- Peak memory comes from the child's own `VmHWM` in `/proc`, sampled about every 0.5 ms. On Linux, `ru_maxrss` reports the spawning process's peak, which would overstate the number. Where `/proc` isn't available (macOS, Windows), memory is shown as `n/a`. Small runs are noisy.
- `--cpp=cc` runs `cc -E` as a child process. Its time is counted, its memory isn't.
- The test projects are synthetic. Real projects will differ, so use these numbers to compare versions of automod, not to predict a particular project.
- Numbers depend on the machine and on what else it is doing. Compare runs on the same machine, and save them with `--json`. Each run prints the CPU and OS it ran on.
