# automod benchmark report

| run | machine | binary |
|---|---|---|
| 65c7141+dirty | AMD Ryzen 5 3600 6-Core Processor, Linux 7.0.5-2-cachyos | 150 KiB |

## plain

| N | templates | files | instances | hub median (ms) | compile (s) | header (KiB) | peak (MiB) |
|---|---|---|---|---|---|---|---|
| 10 | inline | 10 | 0 | 2.9 | 0.05 | 75.0 | 3.1 |
| 50 | inline | 50 | 0 | 12.7 | 0.26 | 367.7 | 8.4 |
| 200 | inline | 200 | 0 | 50.5 | 1.34 | 1499.6 | 28.6 |

## templates

| N | templates | files | instances | hub median (ms) | compile (s) | header (KiB) | peak (MiB) | compile per instance (ms) | header per instance (bytes) |
|---|---|---|---|---|---|---|---|---|---|
| 10 | inline | 2 | 10 | 1.2 | 0.02 | 12.8 | 2.2 | 2.38 | 1306 |
| 10 | source | 2 | 10 | 1.3 | 0.03 | 13.7 | 2.2 | 3.32 | 1401 |
| 50 | inline | 6 | 50 | 3.3 | 0.03 | 49.5 | 3.2 | 0.54 | 1014 |
| 50 | source | 6 | 50 | 4.1 | 0.17 | 54.2 | 3.2 | 3.34 | 1111 |
| 200 | inline | 21 | 200 | 17.5 | 0.13 | 190.1 | 8.0 | 0.67 | 973 |
| 200 | source | 21 | 200 | 20.7 | 0.77 | 209.8 | 8.5 | 3.84 | 1074 |

### templates: source against inline

| N | instances | hub | compile | header | peak |
|---|---|---|---|---|---|
| 10 | 10 | 1.09 | 1.40 | 1.07 | 1.00 |
| 50 | 50 | 1.23 | 6.19 | 1.10 | 0.99 |
| 200 | 200 | 1.18 | 5.73 | 1.10 | 1.07 |

Each cell is source divided by inline, so 1.00 is no difference.

## functors

| N | templates | files | instances | hub median (ms) | compile (s) | header (KiB) | peak (MiB) | compile per instance (ms) | header per instance (bytes) |
|---|---|---|---|---|---|---|---|---|---|
| 10 | inline | 23 | 10 | 2.0 | 0.08 | 24.4 | 2.5 | 7.54 | 2502 |
| 10 | source | 23 | 10 | 2.2 | 0.10 | 25.7 | 2.6 | 9.87 | 2633 |
| 50 | inline | 103 | 50 | 8.6 | 0.37 | 109.4 | 4.6 | 7.50 | 2241 |
| 50 | source | 103 | 50 | 9.2 | 0.54 | 115.9 | 4.5 | 10.70 | 2373 |
| 200 | inline | 403 | 200 | 59.1 | 2.30 | 435.2 | 15.6 | 11.52 | 2228 |
| 200 | source | 403 | 200 | 61.7 | 3.06 | 462.1 | 15.7 | 15.28 | 2366 |

### functors: source against inline

| N | instances | hub | compile | header | peak |
|---|---|---|---|---|---|
| 10 | 10 | 1.06 | 1.31 | 1.05 | 1.04 |
| 50 | 50 | 1.06 | 1.43 | 1.06 | 0.99 |
| 200 | 200 | 1.05 | 1.33 | 1.06 | 1.01 |

Each cell is source divided by inline, so 1.00 is no difference.

## signatures

| N | templates | files | instances | hub median (ms) | compile (s) | header (KiB) | peak (MiB) |
|---|---|---|---|---|---|---|---|
| 10 | inline | 11 | 0 | 1.2 | 0.03 | 15.4 | 2.1 |
| 50 | inline | 51 | 0 | 3.0 | 0.14 | 64.1 | 2.8 |
| 200 | inline | 201 | 0 | 10.5 | 0.53 | 252.2 | 5.2 |

## dispatch

| N | templates | files | instances | hub median (ms) | compile (s) | header (KiB) | peak (MiB) | compile per instance (ms) | header per instance (bytes) |
|---|---|---|---|---|---|---|---|---|---|
| 10 | inline | 2 | 10 | 1.6 | 0.04 | 29.4 | 2.5 | 4.28 | 3007 |
| 10 | source | 2 | 10 | 1.8 | 0.04 | 31.1 | 2.5 | 3.51 | 3182 |
| 50 | inline | 6 | 50 | 5.6 | 0.06 | 130.9 | 4.4 | 1.14 | 2680 |
| 50 | source | 6 | 50 | 5.9 | 0.19 | 139.5 | 4.3 | 3.83 | 2857 |
| 200 | inline | 21 | 200 | 26.8 | 0.39 | 519.0 | 12.5 | 1.95 | 2657 |
| 200 | source | 21 | 200 | 27.8 | 1.08 | 554.9 | 12.8 | 5.42 | 2841 |

### dispatch: source against inline

| N | instances | hub | compile | header | peak |
|---|---|---|---|---|---|
| 10 | 10 | 1.09 | 0.82 | 1.06 | 1.00 |
| 50 | 50 | 1.07 | 3.37 | 1.07 | 0.99 |
| 200 | 200 | 1.04 | 2.78 | 1.07 | 1.03 |

Each cell is source divided by inline, so 1.00 is no difference.

## Notes

- **hub**: wall time of `automod hub` over the repeats, after one warm-up run. It includes process startup and file I/O.
- **compile**: `cc -std=gnu11 -O0 -c` of every file that isn't a template or a signature, summed. In inline mode each file that sees an instance compiles its own copy. In source mode each instance is compiled once, from `gen/`.
- **peak**: the automod process's peak resident memory, sampled about every 0.5 ms. Small runs are noisy.
- **lsp edit**: an unsaved template edit, from `didChange` until the server's reply, which means the header is written. Templates only.
- **per instance**: compile time and header bytes divided by the instance count (functor applications count as instances).
- **templates**: `inline` puts instance code in `mod.h`; `source` writes each instance to `gen/<name>.c`. Scenarios without instances run once.

