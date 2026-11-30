# Benchmarks

Four Python 3 scripts time automod on generated projects and report the results. They use only the standard library, and they run the `automod` binary at the repo root, so run `make` first.

```sh
python3 bench/features.py                 # every feature, at 10 and 50: time, memory, header, C compile
python3 bench/features.py --sizes 10,50,200 --lsp --json run.json
python3 bench/features.py --templates source --scenarios templates  # one template mode
python3 bench/features.py --fragments on --scenarios functors  # mods/<name>.h, included by mod.h
python3 bench/features.py --unity on  # compile unity/group<k>.c instead of each module file
python3 bench/report.py run.json          # Markdown: each scenario, and inline against source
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

`report.py` takes one or more JSON files from `features.py` and writes Markdown. With one file it states the current numbers. With more, the first is the baseline, and each later run shows its change from it in parentheses (positive is slower or bigger). Runs record their machine, and numbers compare well only on the same one.

```sh
python3 bench/report.py run.json --out bench/REPORT.md
```

`bench/REPORT.md` is the report for the current build, from the raw results in `bench/results/current.json`.

## hub.py and lsp.py: plain modules

These two predate `features.py` and are kept for their particular checks.

- **`hub.py`** runs the generator in three modes, `expand`, `c11`, and `cpp=cc`, with `--modes`, `--repeat`, and `--verify`. `--verify` compiles every generated file as strict C99 with `-Wpedantic -Werror`.
- **`lsp.py`** times the language server: startup, the first generation, each unsaved edit (`--edits`), and go-to-definition. Each definition answer is checked against the file it should point to.

Both accept `--sizes`, `--decls` (functions per module), `--exe`, and `--json`.

`synth.py` writes the plain test projects on its own: `python3 bench/synth.py /tmp/proj --files 50`.

## Template modes

Scenarios with instances run in both template modes: `templates=inline` (instance code in `mod.h`, each file that sees an instance compiles its copy) and `templates=source` (each instance is `gen/<name>.c`, compiled once). Use `--templates inline|source` to run one. The report's last section per scenario gives source divided by inline, so 1.00 is no difference.

## Current performance

`bench/REPORT.md` has the full tables for the current build. At 200:

| scenario | inline: hub / compile | source: hub / compile | notes |
|---|---|---|---|
| plain | 51 ms / 6.9 s | | about linear in modules |
| templates, 200 instances | 18 ms / 0.6 s | 20 ms / 3.9 s | template edit in the language server: 17 ms inline, 21 ms source |
| functors, 200 applications | 57 ms / 11.4 s | 61 ms / 15.5 s | two files per application |
| dispatch, 200 instances | 25 ms / 1.6 s | 28 ms / 5.4 s | |
| signatures, 200 modules | 10 ms / 2.7 s | | about linear |

Compile time per instance: about 3 ms inline for templates, and about 20 ms in source mode. Source mode compiles each instance in its own compiler process, so its total compile time is mostly process startup. The headers are 5 to 10% larger in source mode, since they carry the prototypes and the struct bodies.

Functor applications grow faster than linearly in the hub: about 57 ms at 200 applications, 180 ms at 400, and 650 ms at 800. The cause is in the design. A file that imports a template imports every instance of it, so the import count is files times instances: the 800 use files of the 800-application project each import all 800 instances, which is 641,600 imports. Those imports set the size of `deps.mk` (3.2 MB at 400 applications, 12.8 MB at 800) and most of the hub's remaining work on functors.

Changing that is a design decision rather than a speedup. A dependency per template instead of per instance would shrink `deps.mk`, but it changes what make rebuilds, and the imports are part of the language's visibility rules.

## Unity builds

`unity=on` in `automod.conf` compiles the module files as `unity/group<k>.c`, `unity_group` modules to a unit (16 by default). It's opt-in; the default is `off`.

The full sweep, unit sizes 1 to all-in-one at `-O0` and `-O2`, is in `bench/results/unity-sweep.json` (medians of three runs). The tables and the guidance for choosing a size are in [doc/build.md](../doc/build.md#parallel-builds). `--unity on --unity-group N --opt=-O2 --jobs 6` runs one configuration. Hub time doesn't change with unity (within about 7%).

## Method notes

- Timings include process startup and file I/O. Compile time is reported separately.
- Peak memory comes from the child's own `VmHWM` in `/proc`, sampled about every 0.5 ms. On Linux, `ru_maxrss` reports the spawning process's peak, which would overstate the number. Where `/proc` isn't available (macOS, Windows), memory is shown as `n/a`. Small runs are noisy.
- `--cpp=cc` runs `cc -E` as a child process. Its time is counted, its memory isn't.
- The test projects are synthetic. Real projects will differ, so use these numbers to compare versions of automod, not to predict a particular project.
- Numbers depend on the machine and on what else it is doing. Compare runs on the same machine, and save them with `--json`. Each run prints the CPU and OS it ran on.
