"""The types pass's cache. A rebuild with nothing changed writes no new results, so it reads them all back. After
a body edit, the program's output changes and matches a build from scratch: a cached result is never stale. A body
edit in a module nothing else depends on writes only the results it changed. The auto results are the analysis of a
module's auto declarations, which only app has here (auto), so a comment in app re-runs them with its other results."""
import harness

PROJECT = None
MODULES = ['option.c', 'vec.c', 'stats.c', 'app.c', 'run.c']


def entries(p):
    d = p.path('.automod/types/cache')
    return sorted(d.iterdir()) if d.is_dir() else []


def build(p, name):
    p.hub(*MODULES)
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'run.c', '-o', 'run.o')
    p.link(name, ['app.o', 'run.o'])
    return p.output(name)


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    p.write('automod.conf', 'out=mod.h\ndispatch=c11\n')
    for f in MODULES:
        p.write(f, harness.case('cache', f).read_text())
    first = build(p, 'demo')
    before = len(entries(p))
    p.check(before > 0, 'the first build should write the cache')
    build(p, 'demo')
    p.check(len(entries(p)) == before, 'a rebuild with nothing changed should write no new results')
    p.write('vec.c', p.read('vec.c').replace('total += vec_get_(v, i);', 'total += 2 * vec_get_(v, i);'))
    edited = build(p, 'demo')
    p.check(edited != first, 'the template body edit should change the output')
    fresh = harness.Project(None, 'cache-fresh')
    for f in MODULES + ['automod.conf']:
        fresh.write(f, p.read(f))
    p.check(build(fresh, 'demo') == edited, 'a cached build should print what a build from scratch prints')
    seen = set(entries(p))
    p.write('app.c', '/* a comment: the program is the same */\n' + p.read('app.c'))
    p.check(build(p, 'demo') == edited, 'a comment should not change the output')
    new = [f.name.split('-')[0] for f in entries(p) if f not in seen]
    units = sorted(set(new))
    p.check(set(units) <= {'auto', 'bodies', 'c0'}, f'a comment in app.c should re-analyze only app and the bodies, got {units}')
    p.note(f'the cache holds {len(entries(p))} results; the output moved from {first.split()} to {edited.split()}')
