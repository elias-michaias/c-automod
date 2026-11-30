"""package(NAME) in an import or export list: the vendored package's modules by name, tested through
one test per package in the header. An importer depends on the package's stamp, so it rebuilds
when a member's signature changes, and not when only a body changes. The refusals are checked: an
unknown or empty package, a package's own files naming a package, an export without its import, a
malformed package(), and the non-hub commands."""
import shutil
import time

import harness

PROJECT = None
PKG = harness.case('vendor', 'pkg')
MAKEFILE = ('all: demo\nCFLAGS = -std=c99 -Wall -Wextra -Werror -I.\ninclude .automod/deps.mk\n'
            'OBJS := $(shell sed -n \'s/^\\([^ ]*\\.o\\):.*/\\1/p\' .automod/deps.mk)\n'
            'demo: $(OBJS)\n\t$(CC) -o demo $(OBJS)\n%.o: %.c\n\t$(CC) $(CFLAGS) -c $< -o $@\n')

APP = ('#define module app\n#define import (package(lib))\n#include "mod.h"\n'
       'int app_run(void) {\n  lib_vec(int) v = {{0}, 0};\n  lib_vec_int_push(&v, 3);\n'
       '  return lib_vec_int_total(&v) + lib_twice(4);\n}\n')
MID = ('#define module mid\n#define import (package(lib))\n#define export (package(lib))\n#include "mod.h"\n'
       'int mid_f(void) { return 1; }\n')
PLAIN = '#define module plain\n#include "mod.h"\nint plain_f(void) { return 7; }\n'
RUN = ('#define module run\n#define import (app, plain, mid)\n#include "mod.h"\n#include <stdio.h>\n'
       'int main(void) { printf("%d\\n", app_run() + plain_f() + mid_f()); return 0; }\n')


def copy_pkg(p, dest):
    """The package's .c files into dest, with LF line endings whatever the checkout did: the edits
    change bytes, and a changed carriage return in a copied macro is a change the hub rebuilds for."""
    dest.mkdir(parents=True, exist_ok=True)
    for f in PKG.glob('*.c'):
        (dest / f.name).write_bytes(f.read_bytes().replace(b'\r', b''))


def rebuilt(p):
    """What make would compile now, as the object names, sorted in the C locale."""
    out = p.run(['make', '-n']).stdout
    objs = [line.rsplit(' -o ', 1)[1].strip() for line in out.splitlines() if ' -c ' in line]
    return ' '.join(sorted(objs, key=lambda s: s.encode())) + ' '


def expect_rebuilt(p, want):
    got = rebuilt(p)
    if got != want:
        newer = [line.strip() for line in p.run(['make', '-n', '-d']).stdout.splitlines()
                 if 'newer than target' in line][:20]
        raise harness.Check(f'rebuilt [{got}], expected [{want}]\n' + '\n'.join(newer))


def settle():
    """Some make versions compare whole seconds: an edit made in the second of the last build
    wouldn't count as newer, so each edit waits first."""
    time.sleep(2)


def refused(p, files, msg):
    p.hub('app.c', 'mid.c', 'plain.c', 'run.c', *files, ok=False, msg=msg)


def run(p):
    copy_pkg(p, p.path('vendor/foo'))
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\n')
    p.write('app.c', APP)
    p.write('mid.c', MID)
    p.write('plain.c', PLAIN)
    p.write('run.c', RUN)
    p.write('Makefile', MAKEFILE)

    p.hub('app.c', 'mid.c', 'plain.c', 'run.c')
    p.run(['make', '-s'])
    p.check(p.output('demo') == '19', 'the package program should print 19')
    p.check('.automod/stamps/package-lib.stamp' in p.read('.automod/deps.mk').split('app.o:')[1].split('\n')[0],
            'app.o should depend on the package stamp')
    p.check(not any('.automod/mods/lib_' in line for line in p.read('.automod/deps.mk').splitlines() if line.startswith('app.o')),
            'app.o should name no package member\'s signature')
    p.note('package: import and export through package(lib) build and run ok')

    # a body change in the package: the package's copy alone
    settle()
    p.write('vendor/foo/util.c', p.read('vendor/foo/util.c').replace('add_int(x, x)', 'add_int(x, x) + 0'))
    p.hub('app.c', 'mid.c', 'plain.c', 'run.c')
    expect_rebuilt(p, '.automod/vendor/lib/util.o ')
    p.run(['make', '-s'])
    p.note('package: a body change rebuilds the package\'s copy alone ok')

    # a new public function: the package's signature changes, so its importers rebuild
    settle()
    p.write('vendor/foo/util.c', p.read('vendor/foo/util.c') + 'int extra(void) { return 9; }\n')
    p.hub('app.c', 'mid.c', 'plain.c', 'run.c')
    expect_rebuilt(p, '.automod/vendor/lib/util.o app.o mid.o run.o ')
    p.run(['make', '-s'])
    p.note('package: a signature change rebuilds its importers ok')

    # a project module's body: that object alone, and not the modules that import it
    settle()
    p.write('plain.c', PLAIN.replace('return 7;', 'return 8;'))
    p.hub('app.c', 'mid.c', 'plain.c', 'run.c')
    expect_rebuilt(p, 'plain.o ')
    p.run(['make', '-s'])
    p.check(p.output('demo') == '20', 'after the plain.c edit the program should print 20')
    p.note('package: a body change in a project module rebuilds that module alone ok')

    # package(lib) brings in every module of the package: one declaration from each module, a
    # template's instance included, is in scope. A file that imports only lib_util doesn't get the
    # template's names, and its compile says so.
    w = harness.Project(None, 'package-whole')
    copy_pkg(w, w.path('vendor/foo'))
    w.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\n')
    w.write('full.c', '#define module full\n#define import (package(lib))\n#include "mod.h"\n'
            'int full_run(void) {\n  lib_vec(int) v = {{0}, 0};\n  lib_vec_int_push(&v, 3);\n'
            '  lib_vec_int_push(&v, 4);\n  return lib_vec_int_total(&v) + lib_twice(4) + lib_add_int(1, 2);\n}\n')
    w.write('narrow.c', '#define module narrow\n#define import (lib_util)\n#include "mod.h"\n'
            'int narrow_f(void) { return lib_twice(1) + lib_vec_int_total(0); }\n')
    w.write('run.c', '#define module run\n#define import (full)\n#include "mod.h"\n#include <stdio.h>\n'
            'int main(void) { printf("%d\\n", full_run()); return 0; }\n')
    w.hub('full.c', 'narrow.c', 'run.c')
    for f in ['.automod/vendor/lib/util.c', '.automod/vendor/lib/vec.c', 'full.c', 'run.c']:
        w.cc('-std=c99', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f.split('/')[-1][:-2] + '.o')
    w.link('demo', ['util.o', 'vec.o', 'full.o', 'run.o'])
    w.check(w.output('demo') == '18', 'the whole-package program should print 18')
    w.cc('-std=c99', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'narrow.c', '-o', 'narrow.o', ok=False,
         msg='lib_vec_int_total')
    p.note('package: package(lib) brings in every module, and a narrower import doesn\'t ok')

    # the refusals, each with its message
    bad = p.path('bad.c')
    for text, msg in [
        ('#define module bad\n#define import (package(nope))\n#include "mod.h"\n', 'package nope is not a vendor'),
        ('#define module bad\n#define import (package())\n#include "mod.h"\n', 'package takes a package name'),
        ('#define module bad\n#define export (package(lib))\n#include "mod.h"\n', 'export of package lib needs'),
    ]:
        p.write('bad.c', text)
        refused(p, ['bad.c'], msg)
        bad.unlink()
    p.write('vendor/empty/only.h', 'int nothing;\n')
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\nvendor.empty=vendor/empty\n')
    p.write('bad.c', '#define module bad\n#define import (package(empty))\n#include "mod.h"\n')
    refused(p, ['bad.c'], 'package empty has no modules')
    bad.unlink()
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\n')
    p.write('vendor/nested/inner.c', '#define module inner\n#define import (package(lib))\n#include "mod.h"\n'
            'int inner_f(void) { return 1; }\n')
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\nvendor.nest=vendor/nested\n')
    p.hub('app.c', 'mid.c', 'plain.c', 'run.c', ok=False, msg="can't import a package")
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\n')
    shutil.rmtree(p.path('vendor/nested'))
    p.run([harness.EXE, 'print', 'app.c'], ok=False, msg="package(NAME) needs 'automod hub'")
    p.note('package: the refusals are reported ok')

    # an importer that sees only the template depends on its stamp, and the package's stamp,
    # which nothing names now, is removed
    p.write('app.c', '#define module app\n#define import (lib_vec)\n#include "mod.h"\n'
            'int app_run(void) {\n  lib_vec(int) v = {{0}, 0};\n  lib_vec_int_push(&v, 3);\n'
            '  return lib_vec_int_total(&v);\n}\n')
    p.path('mid.c').unlink()
    p.write('run.c', '#define module run\n#define import (app, plain)\n#include "mod.h"\n#include <stdio.h>\n'
            'int main(void) { printf("%d\\n", app_run() + plain_f()); return 0; }\n')
    p.hub('app.c', 'plain.c', 'run.c')
    p.check('.automod/stamps/lib_vec.stamp' in p.read('.automod/deps.mk').split('app.o:')[1].split('\n')[0],
            'app.o should depend on the template\'s stamp')
    p.check(not p.path('.automod/stamps/package-lib.stamp').exists(), 'the package stamp no dependency names is removed')
    p.note('package: a stamp no dependency names is removed ok')
