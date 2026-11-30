#!/usr/bin/env python3
"""Runs the automod tests. `python3 tests/run.py` runs them all; `python3 tests/run.py NAME ...`
runs the named ones, or those whose name starts with NAME. A name is a case's folder name
(functor), or lsp/ and then the test's name (lsp/features).

Each test gets a scratch copy of its project: a case's own folder, unless its module sets
PROJECT to another folder under the repo (tests/cases/c99), or to None for an empty folder. So
the repo's folders aren't changed by a run. A test that passes removes its copy; one that
fails keeps it, and says where it is."""
import importlib.util
import os
import shutil
import sys
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import harness  # noqa: E402


def discover():
    tests = []
    for d in sorted((harness.TESTS / 'cases').iterdir()):
        if (d / 'test.py').is_file():
            tests.append((d.name, d / 'test.py', d))
    for f in sorted((harness.TESTS / 'lsp').glob('test_*.py')):
        tests.append(('lsp/' + f.stem[len('test_'):], f, None))
    return tests


def load(name, path):
    folder = str(path.parent)
    sys.path.insert(0, folder)
    try:
        spec = importlib.util.spec_from_file_location('case_' + name.replace('/', '_'), path)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
    finally:
        sys.path.remove(folder)
    return mod


def _remove(made):
    """Removes the scratch folders made since the first `made` of them."""
    for d in harness.CREATED[made:]:
        shutil.rmtree(d, ignore_errors=True)
    del harness.CREATED[made:]


def run_one(name, path, default_src):
    mod = load(name, path)
    project = getattr(mod, 'PROJECT', default_src)
    if project is not None and not Path(project).is_absolute():
        project = harness.REPO / project
    made = len(harness.CREATED)
    p = harness.Project(project, name.replace('/', '-'))
    try:
        mod.run(p)
    except harness.Skip as s:
        print(f'SKIP {name}: {s}')
        _remove(made)
        return 'skip'
    except harness.Check as c:
        print(f'FAIL {name}: {c}')
        print(f'     kept in {p.dir}')
        return 'fail'
    except Exception:
        print(f'FAIL {name}:')
        traceback.print_exc()
        print(f'     kept in {p.dir}')
        return 'fail'
    print(f'ok   {name}')
    _remove(made)
    return 'ok'


def main(argv):
    tests = discover()
    if argv:
        tests = [t for t in tests if any(t[0] == a or t[0].startswith(a) for a in argv)]
        if not tests:
            print(f'no test matches {" ".join(argv)}')
            return 1
    results = {'ok': 0, 'fail': 0, 'skip': 0}
    for name, path, default_src in tests:
        results[run_one(name, path, default_src)] += 1
    print(f'{results["ok"]} passed, {results["fail"]} failed, {results["skip"]} skipped')
    return 1 if results['fail'] else 0


if __name__ == '__main__':
    if not os.path.exists(harness.EXE):
        print(f'{harness.EXE} is missing: run make first')
        sys.exit(1)
    sys.exit(main(sys.argv[1:]))
