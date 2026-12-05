# Performance

These numbers come from the scripts in [bench/](../bench/README.md). They're for one machine, a 6-core, 12-thread AMD Ryzen 5 3600 on Linux, so use them to compare versions of automod and to choose settings, and measure your own project before you rely on them. The full runs are in `bench/REPORT.md` and `bench/results/`.

## The language server

Measured with `bench/lsp.py` on the plain test projects, with each edit an unsaved change:

| modules | startup | first header | edit (median) | go-to-definition (median) |
|---|---|---|---|---|
| 50 | 0.6 ms | 13 ms | 12 ms | 0.2 ms |
| 200 | 0.6 ms | 52 ms | 51 ms | 0.8 ms |

Each edit regenerates the whole header, so the edit time follows the header's size. The server is the generator's own binary: about 940 KiB on Linux x86-64 with `-O2`, most of it the analyzer's table of clang's builtin declarations, and only against the C library. `make BUILTINS=0` leaves the table out, for a binary of about 475 KiB. The analyzer then can't type a call to a builtin that only the table declares, so a body with such a call is skipped, and a dispatch symbol whose caller has one is refused. A project whose generic code runs the types pass (with dispatch on, or the default monomorphized build) types its callers on each edit too, so its edits are slower; see [The types pass](internals.md#the-types-pass).

## The hub

`automod hub` at 200 instances or modules, from `bench/REPORT.md`. Hub time is the median wall time, and compile time is `cc -O0 -c` summed over the module files.

| scenario | inline: hub / compile | source: hub / compile |
|---|---|---|
| plain modules (200) | 51 ms / 1.3 s | |
| generic types (200 instances) | 18 ms / 0.13 s | 21 ms / 0.77 s |
| functors (200 applications) | 59 ms / 2.3 s | 62 ms / 3.1 s |
| dispatch (200 instances) | 27 ms / 0.39 s | 28 ms / 1.1 s |
| signatures (200 modules) | 11 ms / 0.53 s | |

Compile time per instance of a generic type is 0.7 ms inline and 3.8 ms as a separate file. Functors take about 11 ms per application inline. Source mode compiles each instance in its own process, so most of its extra compile time is process startup.

The hub's time grows faster than linearly in the number of functor applications, since a file that imports a functor sees every instance of it, so the work is files times instances. Stamps keep `deps.mk` small (see [build.md](build.md#stamps)). On the functor project, the hub takes 60, 199, and 750 ms at 200, 400, and 800 applications, where it took 78, 258, and 977 ms before stamps, and peak memory is 13, 27, and 65 MiB, where it was 25, 75, and 255 MiB. The rest of the growth is the work of finding what each file sees.

## Vendored packages

`bench/rename.py` builds a package of N files, one module per file, with a generic type that every file instantiates, and times the vendor path. Measured on the same machine as the rest of this page, median of three runs:

| files | lines | `automod rename` | hub on the copies | hub with `vendor.PREFIX=DIR` | vendor cost |
|---|---|---|---|---|---|
| 50 | 791 | 7 ms | 7 ms | 12 ms | 5 ms |
| 200 | 3,191 | 27 ms | 48 ms | 73 ms | 25 ms |
| 500 | 7,991 | 70 ms | 236 ms | 303 ms | 67 ms |
| 1000 | 15,991 | 150 ms | 969 ms | 1,101 ms | 131 ms |

The renamer is linear: about 0.15 ms per file. The vendor cost is the renamer plus writing the copies. The hub on the copies is the same work as a project that doesn't vendor, and it's where the time is at large sizes. Each file imports the generic type, so it sees all of its instances. Its build file names the type's stamp, not each instance, so for the same 1000 modules as a plain project `deps.mk` is 85 KB, where it was 24 MB before stamps. Most of the hub's remaining time is in working out what each file sees, since each one sees all 1000 instances.

Run `python3 bench/rename.py --files 50,200,500,1000` to reproduce. `bench/results/vendor.json` has the raw numbers.

## Memory

The peak memory of one `cc -O2` process for the functor project, 403 modules with inline instances:

| layout | peak per process |
|---|---|
| separate, largest file | 44 MiB |
| unit of 4 modules | 33 MiB |
| unit of 16 modules | 33 MiB |
| unit of 32 modules | 33 MiB |
| all 403 in one unit | 1403 MiB |

One unit of everything is a single 1.4 GiB compile that can't be split across jobs. Units of 16 to 32 need 33 MiB per job.

## Unity builds

These are the sweep over unit sizes, at 200 modules, six jobs, and the median of three runs (`bench/results/unity-sweep.json`). Compile time is in seconds. Bold is the fastest unit size in each row.

**`-O0`**

| scenario | files | off | unit 4 | unit 8 | unit 16 | unit 32 | all in one |
|---|---|---|---|---|---|---|---|
| dispatch, inline | 21 | 0.40 | **0.31** | 0.55 | 1.00 | 1.25 | 1.25 |
| dispatch, source | 21 | 1.09 | 0.67 | 0.74 | **0.73** | 1.38 | 2.44 |
| functors, inline | 403 | 2.31 | 1.07 | 0.93 | **0.83** | 0.89 | 3.35 |
| functors, source | 403 | 3.06 | 1.61 | 1.33 | **1.24** | 1.24 | 5.32 |
| plain, inline | 200 | 1.34 | 0.96 | 0.96 | 0.94 | **0.89** | 4.07 |
| signatures, inline | 201 | 0.54 | 0.16 | 0.11 | 0.08 | **0.06** | 0.18 |
| generic types, inline | 21 | 0.14 | **0.08** | 0.12 | 0.22 | 0.26 | 0.27 |
| generic types, source | 21 | 0.77 | 0.35 | **0.27** | 0.27 | 0.38 | 1.02 |

**`-O2`**

| scenario | files | off | unit 4 | unit 8 | unit 16 | unit 32 | all in one |
|---|---|---|---|---|---|---|---|
| dispatch, inline | 21 | 0.39 | **0.32** | 0.55 | 1.01 | 1.25 | 1.29 |
| dispatch, source | 21 | 1.35 | **0.93** | 1.14 | 1.26 | 2.27 | 3.05 |
| functors, inline | 403 | 2.63 | 1.36 | 1.21 | **1.07** | 1.19 | 4.24 |
| functors, source | 403 | 3.37 | 1.88 | 1.57 | **1.49** | 1.58 | 6.82 |
| plain, inline | 200 | 2.33 | **2.04** | 2.13 | 2.16 | 2.04 | 9.43 |
| signatures, inline | 201 | 0.63 | 0.25 | 0.19 | 0.16 | **0.14** | 0.55 |
| generic types, inline | 21 | 0.13 | **0.07** | 0.11 | 0.19 | 0.23 | 0.24 |
| generic types, source | 21 | 0.89 | **0.44** | 0.38 | 0.35 | 0.63 | 1.31 |

What the tables say:

- **Units should be at least as many as jobs.** The 21-file projects have 6 units at size 4, one per job, and they're fastest there. At size 16 they have 2 units, which leaves four cores idle, so they're slower than separate files.
- **Large projects want units of 16 to 32.** That's 13 to 25 units for 400 files, which keeps every core busy.
- **One unit is always the slowest.** It's one compiler process, so the other cores do nothing. At `-O2` the all-in-one functor build takes 4.2 s, against 1.1 s at size 16.
- **More cores help both layouts.** With 12 jobs the 200-module functor build takes 1.8 s with separate files and 0.7 s at size 16, against 2.3 s and 0.8 s with 6 jobs.
- **A unit of one module is a little slower than separate files**, by 5 to 9% in the benchmark. The gain comes from grouping, not from the wrapper.

To choose a size, aim for about two units per job, then measure. For a project with N module files and J jobs, N / (2·J) is a starting point. For 21 files on 6 jobs that gives 2, but a size of 4 was faster than 2 in all four 21-file scenarios. For 200 to 400 files, 16 to 32 was the best range.

Unity builds need a parallel build to pay off. Hub time doesn't change with `unity=on`, within about 7%.

## Method

- Timings include process startup and file I/O. Compile time is reported separately.
- Peak memory comes from the child process's own peak in `/proc`, sampled about every 0.5 ms. Where `/proc` isn't available, memory is shown as `n/a`. Small runs are noisy.
- The test projects are synthetic. Real projects will differ, so use these numbers to compare versions of automod, not to predict a particular project.

## Unprefixed modules

`bench/unprefixed.py` builds the same N modules twice: prefixed names (the control), and `#define unprefixed` with bare names. The two groups must have the same symbols and print the same, and they do. Times are the median of five runs, in milliseconds, control then unprefixed. The cold runs start with no `.automod` folder. The edit runs change one function body, so the run cache can't skip them. `cc` is the summed `cc -O0 -c` of what each build compiles, in seconds.

| modules, functions each | cold hub | hub after one edit | cc | files written | header |
|---|---|---|---|---|---|
| 10, 10 | 8.2 / 10.4 | 8.0 / 8.5 | 0.22 / 0.22 | 58 / 69 | 1108 B both |
| 50, 10 | 16.5 / 25.3 | 15.0 / 19.4 | 1.03 / 1.01 | 218 / 269 | 2948 B both |
| 200, 10 | 55.2 / 90.5 | 48.6 / 64.3 | 4.06 / 4.02 | 818 / 1019 | 10048 B both |
| 10, 40 | 11.9 / 17.8 | 11.4 / 13.9 | 0.40 / 0.40 | 58 / 69 | 1108 B both |
| 50, 40 | 32.8 / 62.9 | 30.9 / 43.6 | 1.91 / 1.90 | 218 / 269 | 2948 B both |
| 200, 40 | 119.9 / 237.1 | 112.5 / 159.2 | 7.59 / 7.59 | 818 / 1019 | 10048 B both |

The compile step is the same, since the unprefixed group's copies compile to the same code. The hub is slower, and the cost has two parts:

- **Collecting the names** reads each unprefixed file once to find its declared names, which preprocesses and parses it. The result is cached in `.automod/unprefixed.names`, keyed by the file's text and the cpp flags, so only a changed file is read again. A cold build has no cache, so it pays this for every file. That's about half the cold cost at 40 functions per module.
- **Renaming** writes each file's renamed text, and the unit copy that the build compiles. The renamed text is cached too, keyed by the file's text and the group's names, so a body edit reuses the text of every other file. What's left on an edit is writing and reading the unit copies.

The cost grows with the names each module declares, since the rename looks names up by binary search over a sorted list. A first version scanned linearly, and at 40 functions per module it took 90 ms cold at 50 modules, against 59 ms now.
