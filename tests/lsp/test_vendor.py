"""`automod lsp` with a vendored package: a project file that uses the prefixed names has no
diagnostics, go-to-definition on a vendored name lands in its copy, and opening a file of the package
itself adds nothing unprefixed to the header. Then the same across several projects: a package folder
with its own automod.conf writes its own mod.h; projects that use one prefix for different packages,
and a project nested in one of them, each keep their own definitions and headers."""
import shutil

import harness
from client import Server, check_definition

PROJECT = None
PKG = harness.case('vendor', 'pkg')


def copy_pkg(root, dest):
    """The package's .c files into root/dest, with LF line endings."""
    (root / dest).mkdir(parents=True, exist_ok=True)
    for f in PKG.glob('*.c'):
        (root / dest / f.name).write_bytes(f.read_bytes().replace(b'\r', b''))


def run(p):
    root = p.dir
    copy_pkg(root, 'vendor/foo')
    for f in harness.case('vendor', 'project').glob('*.c'):
        shutil.copy(f, root / f.name)
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\n')
    s = Server(root)
    s.open('app.c')
    s.open('vendor/foo/util.c')
    p.check(not s.diagnostics_for('app.c'), 'the project file should have no diagnostics')
    check_definition('a vendored name lands in the package',
                     s.definition('app.c', 'lib_vec_push_int', 'lib_vec_push_int'), 'vendor/foo/vec.c', 'int vec_push(')

    p.write('pkgapp.c', '#define module pkgapp\n#define import (package(lib))\n'
            '#include "mod.h"\nint pkgapp_f(void) { return lib_twice(2); }\n')
    s.open('pkgapp.c')
    p.check(not s.diagnostics_for('pkgapp.c'), 'a file that imports package(lib) should have no diagnostics')
    check_definition('a name from package(lib) lands in the package',
                     s.definition('pkgapp.c', 'lib_twice', 'lib_twice'), 'vendor/foo/util.c', 'int twice(')
    p.path('pkgapp.c').unlink()
    header = p.read('mod.h')
    p.check('twice(' not in header.replace('lib_twice(', '') and
            'vec_push' not in header.replace('lib_vec', ''),
            'an open file of the package adds no unprefixed name to the header')
    s.close()

    # a package folder with its own automod.conf is a project of its own: its mod.h is written there,
    # and the project that vendors it still has no diagnostics
    p.write('vendor/foo/automod.conf', 'out=mod.h\n')
    s = Server(root)
    s.open('vendor/foo/util.c')
    s.open('app.c')
    p.check((root / 'vendor/foo/mod.h').exists(), 'a package folder with its own automod.conf writes its own mod.h')
    p.check(not s.diagnostics_for('app.c'), 'a project that vendors that package has no diagnostics')
    s.close()

    # a project without vendor, next to one that has: each project's config is its own
    p.write('plain/automod.conf', 'out=mod.h\n')
    p.write('plain/own.c', '#define module own\n#include "mod.h"\nint own_f(void) { return 1; }\n')
    s = Server(root)
    s.open('vendor/foo/util.c')
    s.open('plain/own.c')
    p.check((root / 'plain/mod.h').exists() and 'own_f' in (root / 'plain/mod.h').read_text(),
            'a project without vendor builds next to one with it')
    s.close()

    # a vendored folder that's missing fails that project's header, and nothing else: the server keeps
    # answering (on Windows, the build runs inside the server)
    p.write('broken/automod.conf', 'out=mod.h\nvendor.gone=vendor/nowhere\n')
    p.write('broken/own.c', '#define module own\n#include "mod.h"\nint own_f(void) { return 1; }\n')
    s = Server(root)
    s.open('broken/own.c')
    s.open('app.c')
    p.check(s.proc.poll() is None, 'a missing vendored folder should leave the server answering')
    check_definition('a missing vendored folder leaves the others working',
                     s.definition('app.c', 'lib_vec_push_int', 'lib_vec_push_int'), 'vendor/foo/vec.c', 'int vec_push(')
    s.close()

    # a project whose automod.conf is wrong: its error is reported, and the server goes on
    p.write('badconf/automod.conf', 'out=mod.h\nbuild=gradle\n')
    p.write('badconf/own.c', '#define module own\n#include "mod.h"\nint own_f(void) { return 1; }\n')
    s = Server(root)
    s.open('badconf/own.c')
    s.open('app.c')
    p.check(s.proc.poll() is None, 'a bad automod.conf should leave the server answering')
    check_definition('a bad automod.conf leaves the others working',
                     s.definition('app.c', 'lib_vec_push_int', 'lib_vec_push_int'), 'vendor/foo/vec.c', 'int vec_push(')
    s.close()

    # several projects, each with its own automod.conf, that use one prefix for different packages, and a
    # project nested in one of them: each gets its own definitions and header
    multi = harness.Project(None, 'lsp-vendor-multi')
    for proj, extra in (('a', ''), ('b', 'int b_only(void) { return 2; }\n')):
        copy_pkg(multi.dir, f'{proj}/vendor/foo')
        if extra:
            util = f'{proj}/vendor/foo/util.c'
            multi.write(util, multi.read(util).replace('return add_int(x, x); }', 'return add_int(x, x) + 1; }')
                        + extra)
        multi.write(f'{proj}/automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\n')
    multi.write('a/app.c', '#define module app\n#define import (lib_util)\n#include "mod.h"\n'
                'int a_run(void) { return lib_twice(4); }\n')
    multi.write('b/app.c', '#define module app\n#define import (lib_util)\n#include "mod.h"\n'
                'int b_run(void) { return lib_twice(4) + lib_b_only(); }\n')
    multi.write('a/inner/automod.conf', 'out=mod.h\n')
    multi.write('a/inner/inner.c', '#define module inner\n#include "mod.h"\nint inner_f(void) { return 5; }\n')
    s = Server(multi.dir)
    for name in ['a/app.c', 'b/app.c', 'a/inner/inner.c']:
        s.open(name)
    p.check(all(not s.diagnostics_for(n) for n in ['a/app.c', 'b/app.c', 'a/inner/inner.c']),
            'several projects with one prefix: no diagnostics in any of them')
    check_definition("a project's definition goes to its own package",
                     s.definition('a/app.c', 'lib_twice', 'lib_twice'), 'a/vendor/foo/util.c', 'int twice(')
    check_definition("the other project's own function goes to its own package",
                     s.definition('b/app.c', 'lib_b_only', 'lib_b_only'), 'b/vendor/foo/util.c', 'int b_only(')
    s.close()
    inner_hits = [line for line in multi.read('a/inner/mod.h').split('\n') if 'lib_' in line]
    p.check('lib_b_only' in multi.read('b/mod.h') and 'lib_b_only' not in multi.read('a/mod.h') and
            not inner_hits,
            "a project's header has only its own package's names; a/inner/mod.h has: "
            + ' | '.join(line[:160] for line in inner_hits[:5]))
