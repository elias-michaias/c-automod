"""The types pass: option_map_(&a, twice) names its copy by the own type argument, which the analyzer reads
from the argument's type. twice returns int and half returns float, so the call selects option_int_map_int and
option_int_map_float, with no type named at the call. Each dispatch mode prints 17. A call whose argument is
no owner instance (bad.c, an int *) is refused by the hub, with its line."""
import harness

PROJECT = None
MODES = [('c11', '-std=c11'), ('builtin', '-std=gnu99')]


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode, std in MODES:
        q = harness.Project(harness.case('dispatch_infer'), 'infer-' + mode)
        q.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n')
        q.hub('option.c', 'app.c', 'run.c')
        for f in ['app.c', 'run.c']:
            q.cc(std, '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o'])
        q.check(q.output('demo') == '17', f'dispatch={'builtin' if mode == 'mono' else mode} should print 17')
        p.note(f'dispatch={'builtin' if mode == 'mono' else mode}: the own type argument is read from the call')
    q = harness.Project(harness.case('dispatch_infer'), 'infer-refused')
    q.write('automod.conf', 'out=mod.h\ndispatch=c11\n')
    q.write('bad.c', harness.case('dispatch_infer', 'bad', 'bad.c').read_text())
    q.hub('option.c', 'app.c', 'run.c', 'bad.c', ok=False, msg='no instance of option_map_ takes these argument types')
    p.note('a call with no instance of the owner is refused, with its line')
