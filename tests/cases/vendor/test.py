"""vendor.PREFIX=DIR: a package's files, renamed into .automod/vendor/PREFIX/ by the hub. The project
builds and runs with the copies; an upstream edit reaches the next run; a copy that the package
no longer has is removed; a file of the user's is never replaced; the configurations that would
clash are refused; a package that is also a project keeps its own mod.h out of the copies; and
two projects with one prefix, one nested in the other, keep their own names."""
import shutil

import harness

PROJECT = 'tests/cases/vendor/project'
PKG = harness.case('vendor', 'pkg')
FLAGS = ['-std=c99', '-Wall', '-Wextra', '-Werror', '-I.']


def copy_pkg(p, dest):
    """The package's .c files into dest, with LF line endings whatever the checkout did."""
    dest.mkdir(parents=True, exist_ok=True)
    for f in PKG.glob('*.c'):
        (dest / f.name).write_bytes(f.read_bytes().replace(b'\r', b''))


def build_and_run(p, folder=None, mains=('app.c', 'run.c')):
    """Compiles the copies and the project's files (mains), links, and runs. Returns the output."""
    objs = []
    # vec.c is a template: its instances are the code, and the file itself is not a C translation unit
    sources = sorted(f'.automod/vendor/lib/{f.name}' for f in p.path(folder or '', '.automod/vendor/lib').glob('*.c')
                     if f.name != 'vec.c')
    for src in sources + list(mains):
        obj = src.split('/')[-1][:-2] + '.o'
        p.cc(*FLAGS, '-c', src, '-o', obj, cwd=folder)
        objs.append(obj)
    p.link('demo', objs, cwd=folder)
    return p.output('demo', cwd=folder)


def config(p, text, folder=None):
    p.write(f'{folder}/automod.conf' if folder else 'automod.conf', text)


def refused(p, text, msg, folder=None):
    config(p, 'out=mod.h\n' + text, folder)
    p.hub('app.c', 'run.c', ok=False, msg=msg, cwd=folder)


def run(p):
    copy_pkg(p, p.path('vendor/foo'))
    config(p, 'out=mod.h\nvendor.lib=vendor/foo\n')
    p.hub('app.c', 'run.c')
    p.check(p.path('.automod/vendor/lib/vec.c').exists(), 'the copy of vec.c')
    p.check(p.path('.automod/vendor/lib/util.c').exists(), 'the copy of util.c')
    p.check(p.path('.automod/vendor/lib/rename.map').exists(), 'the rename map')
    p.check('automod: vendored from vendor/foo as lib' in p.read('.automod/vendor/lib/vec.c'), 'the copy is marked')
    p.check('struct lib_vec(lib_T) {' in p.read('.automod/vendor/lib/vec.c'), 'the template is renamed')
    p.check(build_and_run(p) == '15', 'the copies should build and print 15')
    p.note('vendor: copies built and run ok')

    # an edit to the package reaches the next run
    p.write('vendor/foo/util.c', p.read('vendor/foo/util.c').replace(
        'int twice(int x) { return add_int(x, x); }', 'int twice(int x) { return add_int(x, x) + x; }'))
    util = p.path('vendor/foo/util.c')
    p.hub('app.c', 'run.c')
    p.check(build_and_run(p) == '19', 'an upstream edit should print 19')
    p.note('vendor: upstream edit reached the copy ok')

    # a file the package no longer has is removed with its copy
    shutil.move(str(util), str(p.path('util.c.saved')))
    p.hub('app.c', 'run.c', ok=None)
    p.check(not p.path('.automod/vendor/lib/util.c').exists(), 'a copy the package no longer has is removed')
    shutil.move(str(p.path('util.c.saved')), str(util))
    p.hub('app.c', 'run.c')
    p.note('vendor: stale copy removed ok')

    # a file that isn't a copy is the user's, and is left alone
    p.write('.automod/vendor/lib/mine.c', 'int mine(void) { return 0; }\n')
    p.hub('app.c', 'run.c')
    p.check('int mine' in p.read('.automod/vendor/lib/mine.c'), 'a file of the user\'s is kept')
    p.path('.automod/vendor/lib/mine.c').unlink()
    p.note('vendor: a file of the user\'s is kept ok')

    # a copy replaced by a file of the user's is refused
    saved = p.read('.automod/vendor/lib/vec.c')
    p.write('.automod/vendor/lib/vec.c', 'int userfile(void);\n')
    p.hub('app.c', 'run.c', ok=False)
    p.write('.automod/vendor/lib/vec.c', saved)
    p.hub('app.c', 'run.c')
    p.note('vendor: a replaced copy is refused ok')

    # the configurations that would clash
    copy_pkg(p, p.path('vendor/bar'))
    refused(p, 'vendor.lib=vendor/foo\nvendor.lib_x=vendor/bar\n', 'would name the same things')
    refused(p, 'vendor.lib=vendor/foo\nvendor.lib=vendor/bar\n', 'is given twice')
    refused(p, 'vendor=vendor/foo\n', 'a package is vendor.PREFIX=DIR')
    refused(p, 'vendor.2lib=vendor/foo\n', 'needs an identifier as the prefix')
    refused(p, 'vendor.lib=vendor/missing\n', 'is missing, or has no .c or .h files')
    config(p, 'out=mod.h\nvendor.lib=vendor/foo\n')
    for name in ['lib_thing', 'lib']:
        p.write('own.c', f'#define module {name}\n#include "mod.h"\nint {name}_f(void) {{ return 1; }}\n')
        p.hub('own.c', ok=False, msg='has the prefix of vendor lib')
    p.path('own.c').unlink()
    p.note('vendor: clashing configurations refused ok')

    # a prefix dropped from the config takes its copies with it
    config(p, 'out=mod.h\n')
    p.hub('app.c', 'run.c', ok=None)
    p.check(not p.path('.automod/vendor/lib/vec.c').exists(), 'a dropped prefix takes its copies')
    p.check(not p.path('.automod/vendor/lib/rename.map').exists(), 'and its rename map')
    p.note('vendor: a prefix removed from the config takes its copies ok')

    # a package folder that is also a project has its own mod.h, which the copies leave out
    config(p, 'out=mod.h\nvendor.lib=vendor/foo\n')
    p.write('vendor/foo/automod.conf', 'out=mod.h\n')
    p.hub('util.c', 'vec.c', cwd='vendor/foo')
    p.check(p.path('vendor/foo/mod.h').exists(), 'the package writes its own mod.h')
    p.hub('app.c', 'run.c')
    p.check(not p.path('.automod/vendor/lib/mod.h').exists(), 'the copies leave the package\'s mod.h out')
    p.check(build_and_run(p) == '19', 'the project builds with the package as a project, its edit still in place')
    p.path('vendor/foo', 'automod.conf').unlink()
    p.path('vendor/foo', 'mod.h').unlink(missing_ok=True)
    p.path('vendor/foo', 'mod.h.symbols').unlink(missing_ok=True)
    shutil.rmtree(p.path('vendor/foo', '.automod'), ignore_errors=True)
    p.hub('app.c', 'run.c')
    p.note('vendor: a package with its own mod.h vendors without it ok')

    # two projects with one prefix for different packages, and a project nested in one of them
    # with no vendor of its own: each keeps its own copies, header, and names
    multi = 'multi'
    copy_pkg(p, p.path(multi, 'a/vendor/foo'))
    copy_pkg(p, p.path(multi, 'b/vendor/foo'))
    util_b = f'{multi}/b/vendor/foo/util.c'
    p.write(util_b, p.read(util_b).replace('return add_int(x, x); }', 'return add_int(x, x) + 1; }')
            + 'int b_only(void) { return 2; }\n')
    config(p, 'out=mod.h\nvendor.lib=vendor/foo\n', folder=f'{multi}/a')
    config(p, 'out=mod.h\nvendor.lib=vendor/foo\n', folder=f'{multi}/b')
    config(p, 'out=mod.h\n', folder=f'{multi}/a/inner')
    p.write(f'{multi}/a/app.c', '#define module app\n#define import (lib_util)\n#include "mod.h"\n'
            'int a_run(void) { return lib_twice(4); }\n')
    p.write(f'{multi}/b/app.c', '#define module app\n#define import (lib_util)\n#include "mod.h"\n'
            'int b_run(void) { return lib_twice(4) + lib_b_only(); }\n')
    p.write(f'{multi}/a/inner/inner.c', '#define module inner\n#include "mod.h"\nint inner_f(void) { return 5; }\n')
    for proj in ['a', 'b']:
        p.write(f'{multi}/{proj}/main.c', f'#define module main\n#define import (app)\n#include "mod.h"\n'
                f'#include <stdio.h>\nint {proj}_run(void);\n'
                f'int main(void) {{ printf("%d\\n", {proj}_run()); return 0; }}\n')
    p.hub('app.c', 'main.c', cwd=f'{multi}/a')
    p.hub('inner.c', cwd=f'{multi}/a/inner')
    p.hub('app.c', 'main.c', cwd=f'{multi}/b')
    p.check(p.path(multi, 'a/.automod/vendor/lib/util.c').exists(), 'a has its copies')
    p.check(p.path(multi, 'b/.automod/vendor/lib/util.c').exists(), 'b has its copies')
    p.check('lib_b_only' in p.read(f'{multi}/b/mod.h'), 'b\'s header has its own function')
    p.check('lib_b_only' not in p.read(f'{multi}/a/mod.h'), 'a\'s header has no function of b\'s')
    p.check('lib_' not in p.read(f'{multi}/a/inner/mod.h'), 'the nested project gets none of a\'s names')
    p.check(not p.path(multi, 'a/inner/.automod/vendor').exists(), 'the nested project vendors nothing')
    p.check(build_and_run(p, folder=f'{multi}/a', mains=('app.c', 'main.c')) == '8', 'a prints 8')
    p.check(build_and_run(p, folder=f'{multi}/b', mains=('app.c', 'main.c')) == '11', 'b prints 11')
    p.note('vendor: two projects with one prefix, and a nested project, each keep their own ok')
