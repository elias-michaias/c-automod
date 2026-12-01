# Tests

`python3 tests/run.py` runs every test. `make check` builds `automod` and does the same. Give names to run only those: `python3 tests/run.py functor sig` runs the two, and `lsp/` runs the editor tests.

- **`cases/<name>/`** is a project test. Its `test.py` has a `run(p)` function; `p` is a scratch copy of the folder, which holds the test's own files. A test can set `PROJECT` to another folder under the repo (`example/c99`), or to `None` for an empty one. The runner removes the copy when the test passes, and keeps it when it fails.
- **`cases/rename/`** holds the renamer's cases, each a folder of files and an `expect` file, checked by `checker.py`. The first line of `expect` is `ok` or `refuse`; `msg:` names what a refusal must say, `output:` pins what the program prints, and `has:` names a name that must be in `rename.map`. `test.py` also renames a folder whole, to check the relative paths and includes.
- **`lsp/`** holds the tests of the editor server, `test_*.py`, and the `client.py` they share. `lsp/param/` is one of their projects.
- **`harness.py`** has what the tests share: `Project`, which runs `automod` and the C compiler and records failures; `Check` and `Skip`, which end a test; and `c_trait`, for the trait cases that need c-trait's header.

A test passes when it returns, fails when a check raises `Check` (or anything else), and skips when it raises `Skip`, with the reason. The trait cases skip unless `C_TRAIT_H` names c-trait's `trait.h`.

The examples are cases too: `quickstart`, `c99`, `c11`, `param`, and `export` are projects that the README links to, and their `test.py` builds and runs them.
