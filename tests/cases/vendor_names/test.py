"""vendor.PREFIX.names=modules: the package's modules are renamed with the prefix, and its internal
symbols keep their names. The project calls the package's own twice(), and the copies build and print
15. A template module with an internal name that isn't private is refused, since each instance would
declare it."""
import harness

PROJECT = 'tests/cases/vendor_names/project'
PKG = harness.case('vendor', 'pkg')
FLAGS = ['-std=c99', '-Wall', '-Wextra', '-Werror', '-I.']


def copy_pkg(p, dest):
    dest.mkdir(parents=True, exist_ok=True)
    for f in PKG.glob('*.c'):
        (dest / f.name).write_bytes(f.read_bytes().replace(b'\r', b''))


def build_and_run(p):
    objs = []
    sources = sorted(f'.automod/vendor/lib/{f.name}' for f in p.path('.automod/vendor/lib').glob('*.c'))
    for src in sources + ['app.c', 'run.c']:
        obj = src.split('/')[-1][:-2] + '.o'
        p.cc(*FLAGS, '-c', src, '-o', obj)
        objs.append(obj)
    p.link('demo', objs)
    return p.output('demo')


def run(p):
    copy_pkg(p, p.path('vendor/foo'))
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/foo\nvendor.lib.names=modules\n')
    p.hub('app.c', 'run.c')
    vec = p.read('.automod/vendor/lib/vec.c')
    util = p.read('.automod/vendor/lib/util.c')
    p.check(harness.has_line(vec, '#define template lib_vec, (T: type)'), 'the module is renamed')
    p.check('int twice(int x)' in util, 'the internal function keeps its name')
    p.check('lib_twice' not in util, 'the internal function is not prefixed')
    p.check('ord twice' not in p.read('.automod/vendor/lib/rename.map'), 'the map has no internal name')
    p.check(build_and_run(p) == '15', 'the copies should build and print 15')
    p.note('vendor_names: modules renamed, internal names kept ok')

    p.write('vendor/bad/box.c', '#define template box, (T: type)\n#include "mod.h"\n// -- private\n'
            '#define T int\nstruct box(T) { T v; };\nint helper(T x) { return x; }\n')
    p.write('automod.conf', 'out=mod.h\nvendor.lib=vendor/bad\nvendor.lib.names=modules\n')
    p.hub('app.c', 'run.c', ok=False,
          msg="'helper' uses the template's parameter in its head but has no type list")
    p.note('vendor_names: an internal name in a template is refused ok')
