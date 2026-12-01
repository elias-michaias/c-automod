"""unity=on: the module files compile as .automod/unity/group<k>.c, several to a file. unity_group sets how many
(0 for all), unity_exclude keeps modules out, and switching off removes the files. Each layout links and
prints the same result."""
from harness import has_line

PROJECT = 'tests/cases/source'


def run(p):
    p.write('automod.conf', 'out=mod.h\ntemplates=source\nunity=on\n')
    p.hub('vec.c', 'app.c', 'main.c')
    p.check(p.path('.automod/unity/group0.c').exists(), 'one group file')
    p.check('unity group of mod.h' in p.read('.automod/unity/group0.c'), 'the group file is marked')
    p.check(not p.path('.automod/unity/group1.c').exists(), 'unity_group=0 puts everything in one group')
    p.check(has_line(p.read('.automod/deps.mk'), 'AUTOMOD_UNITY = .automod/unity/group0.o'), '.automod/deps.mk names the group')
    p.check(not has_line(p.read('.automod/deps.mk'), 'app.o:'), '.automod/deps.mk names no module object')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', '.automod/unity/group0.c', '-o', 'group0.o')
    p.link('demo', ['group0.o'])
    p.check(p.output('demo') == '4', 'one group should print 4')
    p.note('unity: one group ok')

    p.write('automod.conf', 'out=mod.h\ntemplates=source\nunity=on\nunity_group=1\n')
    p.hub('vec.c', 'app.c', 'main.c')
    p.check(p.path('.automod/unity/group3.c').exists(), 'unity_group=1 makes a file per unit (vec has a module unit and a template)')
    p.check(not p.path('.automod/unity/group4.c').exists(), 'and no more')
    p.check(has_line(p.read('.automod/deps.mk'), 'AUTOMOD_UNITY = .automod/unity/group0.o .automod/unity/group1.o .automod/unity/group2.o .automod/unity/group3.o'),
            '.automod/deps.mk names all four groups')
    p.path('demo').unlink(missing_ok=True)
    for g in ['group0', 'group1', 'group2', 'group3']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f'.automod/unity/{g}.c', '-o', f'.automod/unity/{g}.o')
    p.link('demo', ['.automod/unity/group0.o', '.automod/unity/group1.o', '.automod/unity/group2.o', '.automod/unity/group3.o'])
    p.check(p.output('demo') == '4', 'one module per group should print 4')
    p.note('unity: one module per group ok')

    p.write('automod.conf', 'out=mod.h\ntemplates=source\nunity=on\nunity_exclude=app\n')
    p.hub('vec.c', 'app.c', 'main.c')
    p.check('app.c' not in p.read('.automod/unity/group0.c'), 'an excluded module is not in a group')
    p.check(has_line(p.read('.automod/deps.mk'), 'app.o: '), 'an excluded module has its own object')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', '.automod/unity/group0.c', '-o', 'group0.o')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.link('demo', ['group0.o', 'app.o'])
    p.check(p.output('demo') == '4', 'the excluded module should link and print 4')
    p.note('unity: excluded module ok')

    p.write('automod.conf', 'out=mod.h\ntemplates=source\nunity=off\n')
    p.hub('vec.c', 'app.c', 'main.c')
    p.check(not p.path('.automod/unity/group0.c').exists(), 'unity=off removes the group files')
    p.check('AUTOMOD_UNITY' not in p.read('.automod/deps.mk'), 'unity=off: .automod/deps.mk names no group')
    p.check(has_line(p.read('.automod/deps.mk'), 'app.o: '), 'unity=off: each module has its object')
    p.note('unity: off ok')

    p.write('automod.conf', 'out=mod.h\nunity=maybe\n')
    p.hub('vec.c', 'app.c', 'main.c', ok=False)
    p.write('automod.conf', 'out=mod.h\nunity=on\nunity_group=many\n')
    p.hub('vec.c', 'app.c', 'main.c', ok=False)
    p.note('unity: bad values are errors')
