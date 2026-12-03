# Benchmarks

Five Python 3 scripts time automod on generated projects and report the results. They use only the standard library, and they run the `automod` binary at the repo root, so run `make` first.

```sh
python3 bench/features.py                 # every feature, at 10 and 50: time, memory, header, C compile
python3 bench/features.py --sizes 10,50,200 --lsp --json run.json
python3 bench/features.py --templates source --scenarios templates  # one template mode
python3 bench/features.py --fragments on --scenarios functors  # .automod/mods/<name>.h, included by mod.h
python3 bench/features.py --unity on  # compile .automod/unity/group<k>.c instead of each module file
python3 bench/report.py run.json          # Markdown: each scenario, and inline against source
python3 bench/hub.py                      # plain modules: wall time per mode, header size, --verify
python3 bench/lsp.py                      # plain modules in the language server: edits, go-to-definition
python3 bench/rename.py --files 50,200,500  # the vendor path: the renamer, and the hub with a vendored package
python3 bench/unprefixed.py --sizes 10,50,200 --decls 10  # #define unprefixed against prefixed names: hub, edit, compile, files
```

`python3 tests/run.py bench` runs `features.py`, `report.py`, and `rename.py` at a tiny size, so they stay working. It's part of `make check`.

## features.py: what each scenario builds

Every scenario takes a size N, the main count, and writes a project into a temporary directory.

| scenario | what it builds | N is |
|---|---|---|
| `plain` | modules that each import the one before, as `synth.py` writes them | modules |
| `templates` | one template `tpl, (t: type)`, with N instances used from about N/10 files | instances |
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

## rename.py: the vendor path

`rename.py` builds a package of N files, where each file declares a module, a struct, a file-scope macro call, and functions that call the previous file's. File 0 is a template, and every other file instantiates it, so the package has N-1 instances. It reports the time of `automod rename` on the package, of `automod hub` on the copies as local files, and of `automod hub` in a project that vendors the package. The difference between the last two is what the vendor step adds.

## Results

The numbers and what they mean are in [doc/performance.md](../doc/performance.md). `REPORT.md` is the full report for the current build, generated from `results/current.json`.

## Unity builds

`--unity on --unity-group N --opt=-O2 --jobs 6` runs one unity configuration. The sweep over unit sizes is in `results/unity-sweep.json`, and [doc/performance.md](../doc/performance.md#unity-builds) has the tables. Hub time doesn't change with unity (within about 7%).

## Method notes

- Timings include process startup and file I/O. Compile time is reported separately.
- Peak memory comes from the child's own `VmHWM` in `/proc`, sampled about every 0.5 ms. On Linux, `ru_maxrss` reports the spawning process's peak, which would overstate the number. Where `/proc` isn't available (macOS, Windows), memory is shown as `n/a`. Small runs are noisy.
- `--cpp=cc` runs `cc -E` as a child process. Its time is counted, its memory isn't.
- The test projects are synthetic. Real projects will differ, so use these numbers to compare versions of automod, not to predict a particular project.
- Numbers depend on the machine and on what else it is doing. Compare runs on the same machine, and save them with `--json`. Each run prints the CPU and OS it ran on.

## unprefixed.py: what `#define unprefixed` costs

Two groups of N plain modules, each importing the one before, with functions and a struct in each. The control writes every name with its module's prefix. The other writes its own names bare and marks each file `#define unprefixed`, so the renamer copies its names with the prefix. The script first checks the two groups have the same symbols and print the same, then measures, cold and on one body edit (which the run cache can't skip):

- `cold`, `edit`: hub wall time, median over `--repeat`
- `cc`: `cc -O0 -c` of what each build compiles, summed (the module's unit copy for the unprefixed group)
- `files`: the files the hub writes under `.automod`
- `header`: `mod.h` bytes

`--decls` is the number of functions per module: the renamer's cost grows with the names each module declares, so run it at 10 and at 40. `bench/results/unprefixed-d10.json` and `unprefixed-d40.json` are the runs behind the numbers in `doc/performance.md`.
