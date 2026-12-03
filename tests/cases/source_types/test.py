"""templates=source with an ordinary type beside the template. option.c declares an enum that its instances use, and
option(option(int)) holds option(int) by value. Built as source, each instance is its own file in gen/, and the
program prints what the inline build prints. A rebuild after a template body edit compiles only the template's unit
and the instances that changed, not the files that use them."""
import glob
import harness

PROJECT = None
MODULES = ['option.c', 'vec.c', 'stats.c', 'app.c', 'run.c']
STD = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def build(p, mode):
    conf = 'out=mod.h\ndispatch=c11\n' + ('templates=source\n' if mode == 'source' else '')
    p.write('automod.conf', conf)
    p.hub(*MODULES)
    objs = []
    for f in sorted(glob.glob(str(p.path('.automod/units/*.c')))) + sorted(glob.glob(str(p.path('.automod/gen/*.c')))):
        rel = p.path(f).relative_to(p.dir).as_posix()
        obj = rel[:-2].replace('/', '_') + '.o'
        p.cc(*STD, '-c', rel, '-o', obj)
        objs.append(obj)
    for f in ['app.c', 'run.c']:
        if p.path('.automod/units', f[:-2] + '.c').exists():
            continue
        p.cc(*STD, '-c', f, '-o', f[:-2] + '.o')
        objs.append(f[:-2] + '.o')
    p.link('demo', objs)
    return p.output('demo')


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for f in MODULES:
        p.write(f, harness.case('source_types', f).read_text())
    inline = build(p, 'inline')
    p.check(inline.split() == ['5', '20', '126', '20', '25', '20', '5'], f'inline should print the known values, got {inline!r}')
    q = harness.Project(None, 'source-types')
    for f in MODULES:
        q.write(f, p.read(f))
    source = build(q, 'source')
    p.check(source == inline, f'source should print what inline prints: {source!r} vs {inline!r}')
    p.note('templates=source builds with an enum beside the template and a nested instance')
