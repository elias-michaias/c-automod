"""The types pass's rounds as Windows runs them: each one this program started again (no fork), told by the
environment which round it is. AUTOMOD_TYPES_SPAWN=1 takes that path on any system. The tagged project (several
rounds, pending calls, the monomorphized run) builds the same header, units and monomorphized files either way, and
its program prints the same."""
import os

import harness

PROJECT = None
MODULES = ['option.c', 'result.c', 'list.c', 'parse.c', 'app.c', 'run.c']


def build(name, spawn):
    q = harness.Project(harness.case('tagged'), name)
    q.write('automod.conf', 'out=mod.h\ndispatch=c11\n')
    if spawn:
        os.environ['AUTOMOD_TYPES_SPAWN'] = '1'
    try:
        q.hub(*MODULES)
    finally:
        os.environ.pop('AUTOMOD_TYPES_SPAWN', None)
    files = {}
    for f in sorted(q.dir.rglob('*')):
        rel = f.relative_to(q.dir).as_posix()
        if f.is_file() and (rel == 'mod.h' or rel.startswith(('.automod/views/', '.automod/units/', '.automod/mono/'))):
            files[rel] = f.read_bytes()
    objs = []
    for f in ['app.c', 'run.c', 'parse.c']:
        q.cc('-std=gnu11', '-w', '-I.', '-c', f, '-o', f[:-2] + '.o')
        objs.append(f[:-2] + '.o')
    q.link('demo', objs)
    return files, q.output('demo')


def run(p):
    forked, out_f = build('types-spawn-fork', False)
    spawned, out_s = build('types-spawn-spawn', True)
    p.check(sorted(forked) == sorted(spawned), 'both builds should write the same files')
    diff = [f for f in forked if forked[f] != spawned.get(f)]
    p.check(not diff, f'the spawned rounds should write the same files: {diff[:5]}')
    p.check(out_f == out_s, f'the programs should print the same: {out_f!r} and {out_s!r}')
    p.note(f'{len(forked)} files the same, and the program prints the same')
