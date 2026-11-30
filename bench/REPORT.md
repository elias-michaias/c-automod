# automod benchmark: dispatch on any argument vs the first

| run | machine | binary |
|---|---|---|
| c7b00b2 | AMD Ryzen 5 3600 6-Core Processor, Linux 7.0.5-2-cachyos | 137 KiB |
| working-tree | AMD Ryzen 5 3600 6-Core Processor, Linux 7.0.5-2-cachyos | 137 KiB |

The first run is the baseline. Later runs show their change from it in parentheses: positive is slower or bigger.

## plain

| N | files | instances | hub median (ms) c7b00b2 | hub median (ms) working-tree | compile (s) c7b00b2 | compile (s) working-tree | header (KiB) c7b00b2 | header (KiB) working-tree | peak (MiB) c7b00b2 | peak (MiB) working-tree |
|---|---|---|---|---|---|---|---|---|---|---|
| 10 | 10 | 0 | 3.8 | 3.8 (+2%) | 0.24 | 0.24 (+0%) | 69.6 | 69.6 (+0%) | 5.1 | 5.3 (+3%) |
| 50 | 50 | 0 | 16.8 | 16.9 (+1%) | 1.31 | 1.31 (-0%) | 340.7 | 340.7 (+0%) | 18.8 | 18.9 (+0%) |
| 200 | 200 | 0 | 69.6 | 71.7 (+3%) | 6.86 | 6.86 (+0%) | 1391.6 | 1391.6 (+0%) | 69.7 | 69.7 (+0%) |

## templates

| N | files | instances | hub median (ms) c7b00b2 | hub median (ms) working-tree | compile (s) c7b00b2 | compile (s) working-tree | header (KiB) c7b00b2 | header (KiB) working-tree | peak (MiB) c7b00b2 | peak (MiB) working-tree | lsp edit (ms) c7b00b2 | lsp edit (ms) working-tree | compile per instance (ms) c7b00b2 | compile per instance (ms) working-tree | header per instance (bytes) c7b00b2 | header per instance (bytes) working-tree |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 10 | 2 | 10 | 1.4 | 1.5 (+6%) | 0.02 | 0.02 (+1%) | 12.5 | 12.5 (+0%) | 2.5 | 2.5 (+1%) | 1.18 | 1.17 (-1%) | 2.20 | 2.22 (+1%) | 1284 | 1284 (+0%) |
| 50 | 6 | 50 | 7.7 | 8.1 (+5%) | 0.12 | 0.12 (+0%) | 48.5 | 48.5 (+0%) | 6.3 | 6.3 (+0%) | 8.52 | 8.25 (-3%) | 2.38 | 2.38 (+0%) | 992 | 992 (+0%) |
| 200 | 21 | 200 | 90.7 | 92.1 (+2%) | 0.61 | 0.61 (-0%) | 185.8 | 185.8 (+0%) | 29.3 | 29.5 (+1%) | 100.36 | 102.30 (+2%) | 3.03 | 3.03 (-0%) | 951 | 951 (+0%) |

## functors

| N | files | instances | hub median (ms) c7b00b2 | hub median (ms) working-tree | compile (s) c7b00b2 | compile (s) working-tree | header (KiB) c7b00b2 | header (KiB) working-tree | peak (MiB) c7b00b2 | peak (MiB) working-tree | compile per instance (ms) c7b00b2 | compile per instance (ms) working-tree | header per instance (bytes) c7b00b2 | header per instance (bytes) working-tree |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 10 | 23 | 10 | 2.8 | 2.8 (+0%) | 0.32 | 0.32 (+0%) | 23.9 | 23.9 (+0%) | 3.5 | 3.5 (+0%) | 31.91 | 32.02 (+0%) | 2446 | 2446 (+0%) |
| 50 | 103 | 50 | 25.9 | 26.5 (+2%) | 1.85 | 1.86 (+0%) | 106.7 | 106.7 (+0%) | 9.1 | 9.3 (+2%) | 37.07 | 37.17 (+0%) | 2185 | 2185 (+0%) |
| 200 | 403 | 200 | 483.8 | 494.0 (+2%) | 11.41 | 11.40 (-0%) | 424.3 | 424.3 (+0%) | 33.7 | 33.7 (+0%) | 57.07 | 57.02 (-0%) | 2172 | 2172 (+0%) |

## signatures

| N | files | instances | hub median (ms) c7b00b2 | hub median (ms) working-tree | compile (s) c7b00b2 | compile (s) working-tree | header (KiB) c7b00b2 | header (KiB) working-tree | peak (MiB) c7b00b2 | peak (MiB) working-tree |
|---|---|---|---|---|---|---|---|---|---|---|
| 10 | 11 | 0 | 1.2 | 1.2 (+1%) | 0.13 | 0.13 (+1%) | 14.8 | 14.8 (+0%) | 2.4 | 2.4 (+0%) |
| 50 | 51 | 0 | 3.5 | 3.5 (-2%) | 0.67 | 0.66 (-1%) | 61.1 | 61.1 (+0%) | 4.3 | 4.2 (-0%) |
| 200 | 201 | 0 | 12.9 | 13.0 (+0%) | 2.66 | 2.66 (-0%) | 239.9 | 239.9 (+0%) | 11.1 | 11.2 (+0%) |

## dispatch

| N | files | instances | hub median (ms) c7b00b2 | hub median (ms) working-tree | compile (s) c7b00b2 | compile (s) working-tree | header (KiB) c7b00b2 | header (KiB) working-tree | peak (MiB) c7b00b2 | peak (MiB) working-tree | compile per instance (ms) c7b00b2 | compile per instance (ms) working-tree | header per instance (bytes) c7b00b2 | header per instance (bytes) working-tree |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 10 | 2 | 10 | 2.1 | 2.1 (-4%) | 0.04 | 0.04 (+2%) | 28.7 | 28.8 (+0%) | 3.2 | 3.2 (-2%) | 4.11 | 4.19 (+2%) | 2942 | 2954 (+0%) |
| 50 | 6 | 50 | 15.0 | 15.3 (+2%) | 0.25 | 0.25 (-1%) | 127.9 | 128.4 (+0%) | 8.6 | 8.6 (+0%) | 4.98 | 4.95 (-1%) | 2619 | 2630 (+0%) |
| 200 | 21 | 200 | 173.6 | 179.1 (+3%) | 1.62 | 1.65 (+2%) | 507.3 | 509.3 (+0%) | 38.3 | 38.5 (+1%) | 8.10 | 8.23 (+2%) | 2597 | 2607 (+0%) |

## Notes

- **hub**: wall time of `automod hub` over the repeats, after one warm-up run. It includes process startup and file I/O.
- **compile**: `cc -std=gnu11 -O0 -c` of every file that isn't a template or a signature, summed. Each file that sees an instance compiles its own copy, so compile time grows with instances times the files that see them.
- **peak**: the automod process's peak resident memory, sampled about every 0.5 ms. Small runs are noisy.
- **lsp edit**: an unsaved template edit, from `didChange` until the server's reply, which means the header is written. Templates only.
- **per instance**: compile time and header bytes divided by the instance count (functor applications count as instances).

