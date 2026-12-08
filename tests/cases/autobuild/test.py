"""autobuild: the hub's own build, `automod build`. A project of automod packages and nothing else
builds with one command and no build file: the hub writes the header and its list of sources, and
the compiler compiles and links them. The flags are the compiler's, as they are for the compiler,
and the ones the hub reads (-I, -D, -std) go to it too. Each object is cached under .automod/build,
keyed by its source and what it reads, so an unchanged build recompiles nothing, an edit
recompiles one file, and a change to the flags recompiles them all. The program is what the
sources make, and -o names it."""
import os

import harness

PROJECT = None
FLAGS = ['-Wall', '-Wextra', '-Werror', '-I.']
QUICKSTART = sorted(f.name for f in harness.case('quickstart').glob('*.c'))
EXPECTED = '1 1 7\n2 ints, 1 doubles, largest 4\n2 distinct'


def objects(p):
    return sorted(f for f in os.listdir(p.path('.automod/build')) if f.endswith('.o'))


def run(p):
    exe = harness.EXE
    for name in QUICKSTART:
        p.write(name, harness.case('quickstart', name).read_text())

    # one command, no config: the hub's defaults, and the compiler's flags
    p.run([exe, 'build', '-o', 'app', *FLAGS, *QUICKSTART])
    got = p.output('app')
    p.check(got == EXPECTED, f'automod build should print what the quickstart does, got {got!r}')
    made = objects(p)
    p.check(made, 'the objects should be cached under .automod/build')
    p.note('automod build: no config, and the program prints what it should')

    # an unchanged build recompiles nothing: the objects keep their times
    before = {f: p.path('.automod/build', f).stat().st_mtime_ns for f in made}
    p.run([exe, 'build', '-o', 'app', *FLAGS, *QUICKSTART])
    after = {f: p.path('.automod/build', f).stat().st_mtime_ns for f in objects(p)}
    p.check(before == after, 'an unchanged build should recompile nothing')
    p.note('an unchanged build recompiles nothing')

    # an edit recompiles its file, and the program changes with it
    p.write('even.c', p.read('even.c').replace('n == 0 ? 1 :', 'n == 0 ? 3 :'))
    p.run([exe, 'build', '-o', 'app', *FLAGS, *QUICKSTART])
    changed = [f for f in objects(p) if before.get(f) != p.path('.automod/build', f).stat().st_mtime_ns]
    p.check(len(changed) == 1, f'an edit should recompile one object, recompiled {changed}')
    got = p.output('app')
    p.check(got.startswith('3 3 7'), f'the edit should reach the program, got {got!r}')
    p.note('an edit recompiles one object, and reaches the program')

    # a change to the flags recompiles them all
    p.run([exe, 'build', '-o', 'app', *FLAGS, '-O2', *QUICKSTART])
    changed = [f for f in objects(p) if before.get(f) != p.path('.automod/build', f).stat().st_mtime_ns]
    p.check(len(changed) == len(objects(p)), f'new flags should recompile every object, recompiled {changed}')
    p.note('new flags recompile every object')

    # the generic projects build the same way: the hub's own sources, and no config
    q = harness.Project(None, 'autobuild-generic')
    for f in harness.case('generic_fn').glob('*.c'):
        q.write(f.name, f.read_text())
    q.run([exe, 'build', '-o', 'demo', *FLAGS, 'app.c', 'num.c', 'num_more.c', 'num_plain.c', 'seq.c', 'vec.c'])
    got = q.output('demo')
    q.check(got == '4 2.5 10 10\nq 4.5 9 7\n3 10 35 16 5\n7 2.5 11 0.25 101\n6.5 12 15 9 42',
            f'generic code should build with automod build, got {got!r}')
    p.note('generic code builds, and prints what its own test does')

    # a compile error is the compiler's, and the build stops
    q.write('bad.c', 'int bad(void) { return nope; }\n')
    q.run([exe, 'build', '-o', 'demo', *FLAGS, 'bad.c', 'app.c'], ok=False, msg='bad.c')
    p.note('a compile error stops the build')
