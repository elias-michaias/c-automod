# The language server

`automod lsp` regenerates `mod.h` from your unsaved buffers. Every change in the editor rewrites the header, so importers see new declarations while you type, without saving. It also answers go-to-definition for top-level names (functions, types, macros, typedefs, globals). It does not do diagnostics, completion, or hover; run clangd alongside it for those.

## Small and fast

The server is not a separate program. `automod lsp` is the generator's own executable, about 97 KB on Linux x86-64 with `-O2`. It links only against libc, with no runtime or daemon, so it starts in about a millisecond and is cheap to leave running.

Each edit regenerates the whole header from the open buffers, and the server finishes that before it answers the next request. On the test machine (AMD Ryzen 5 3600, Linux), a 50-module project (4,600 lines) regenerates in about 15 ms and a 200-module project (18,400 lines) in about 60 ms. Go-to-definition answers in under a millisecond at both sizes. [`bench/`](../bench/README.md) has the scripts behind these numbers, so you can measure your own project.

## Configuration

`automod.conf` in the workspace root (read by the server) or in the current directory (read by `automod hub`, `gen`, and `link`). It is `key=value` per line, with `#` for comments:

```
out=mod.h
typedefs=c11  # the header repeats identical typedefs
```

`out` defaults to `.cmod/mod.h` and is used by `hub` when `-o` is absent. `typedefs` defaults to `expand`. Command-line options override the file.

## Editor setup

Enable both servers for C. Automod starts only where `automod.conf` exists. clangd needs the same `-std` and `-I` flags as your build, for example in `compile_flags.txt`. After the first generation, restart clangd once so it reads the new `mod.h`.

## Go-to-definition

With both servers running, `gd` asks clangd first. An answer inside `mod.h` is mapped back to the source line through the `#line` directives automod writes, and the identifier must match the word under the cursor; otherwise clangd is looking at an old header and its answer is dropped. If clangd has nothing, automod's top-level symbol table answers. Fields and locals come from clangd. Without clangd they get a "no definition found" message.

Turn the override off with `vim.g.automod_gd = false` in `init.lua`. That keeps the server but leaves `gd` to NvChad's default, which merges every server's answer, so `mod.h` can still show up. To run clangd alone, set `vim.g.automod_lsp = false`.

## Troubleshooting

- **`gd` lands in `mod.h`:** check that both servers are attached (`:lua print(vim.inspect(vim.tbl_map(function(c) return c.name end, vim.lsp.get_clients({ bufnr = 0 }))))`) and what `gd` maps to (`:verbose nmap gd`). Restart clangd. If it still happens with `vim.g.automod_lsp = false` too, the problem is clangd's, not automod's.
- **`mod.h` isn't updating:** read the log with `:lua vim.cmd.edit(vim.lsp.get_log_path())`. `header generation failed` means regeneration stopped, usually at a typedef or ownership error printed just before it.
- **A declaration is missing from `mod.h`:** check that it isn't `// -- private`, that its macro is expanded (`--cpp=cc` for system macros), and whether it's a by-value cross-file type.

## Reporting a problem

If `gd` is breaking, open an issue at https://github.com/elias-michaias/c-automod/issues with the output of `:checkhealth vim.lsp`, the output of `:verbose nmap gd`, the log, a minimal set of files that shows the problem, and what you expected. Say whether it still happens with `vim.g.automod_lsp = false`.
