"""build=: a comma-separated list of the build files to write (make, ninja, cmake, json, just,
meson). Each describes the same objects, and each tool that's installed builds the same
program from them. A format that isn't listed is removed, but only if automod wrote it."""
import json
import shutil
import time

import harness

PROJECT = 'tests/cases/source'
SOURCE = ['vec.c', 'app.c', 'main.c']
UNITY = 'templates=source\nunity=on\nunity_group=1\n'
# one group per unit: app, main, the instance vec_int, and vec's module unit (its template is a unit of its own)
GROUPS = ['.automod/unity/group%d.o' % i for i in range(4)]


def compiles(out):
    """How many compile steps a build tool printed: lines that start with CC, on either stream."""
    return sum(1 for line in out.splitlines() if line.startswith('CC'))


def tool(name):
    return shutil.which(name) is not None


def run(p):
    p.write('automod.conf', 'out=mod.h\n' + UNITY + 'build=make,ninja,cmake,json\n')
    p.hub(*SOURCE)
    p.check(p.path('.automod/deps.mk').exists(), 'make: deps.mk')
    p.check(p.path('.automod/automod.ninja').exists(), 'ninja: automod.ninja')
    p.check(p.path('.automod/automod.cmake').exists(), 'cmake: automod.cmake')
    p.check(p.path('.automod/automod.json').exists(), 'json: automod.json')
    p.check('AUTOMOD_UNITY = ' in p.read('.automod/deps.mk'), 'make: the unity groups')
    objects = json.loads(p.read('.automod/automod.json'))['objects']
    p.check(len(objects) == len(GROUPS), f'json should list {len(GROUPS)} objects, lists {len(objects)}')
    p.note('build: files written ok')

    if tool('ninja'):
        p.run(['ninja', '-f', '.automod/automod.ninja', 'automod_objects'])
        p.link('demo', GROUPS)
        p.check(p.output('demo') == '4', 'ninja: the program should print 4')
        p.note('build: ninja ok')
    else:
        p.note('build: ninja not installed, skipped')

    if tool('cmake'):
        p.write('CMakeLists.txt', 'cmake_minimum_required(VERSION 3.16)\nproject(automod_build C)\n'
                'include(.automod/automod.cmake)\nadd_executable(demo ${AUTOMOD_SOURCES})\n'
                'target_include_directories(demo PRIVATE ${CMAKE_CURRENT_LIST_DIR})\n')
        p.run(['cmake', '-S', '.', '-B', 'cbuild'])
        p.run(['cmake', '--build', 'cbuild'])
        p.check(p.output('cbuild/demo') == '4', 'cmake: the program should print 4')
        p.note('build: cmake ok')
    else:
        p.note('build: cmake not installed, skipped')

    # make runs its own rule: the make file that's always here
    p.write('Makefile.test', 'CFLAGS = -std=gnu11 -I.\ninclude .automod/deps.mk\nOBJS = $(AUTOMOD_UNITY)\n'
            'demo: $(OBJS)\n\t$(CC) -o $@ $(OBJS)\n')
    p.run(['make', '-f', 'Makefile.test', 'demo'])
    p.check(p.output('demo') == '4', 'make: the program should print 4')
    p.note('build: make ok')

    if tool('just'):
        p.write('automod.conf', 'out=mod.h\n' + UNITY + 'build=just\n')
        p.hub(*SOURCE)
        for obj in p.path('.automod/unity').glob('*.o'):
            obj.unlink()
        p.path('demo').unlink(missing_ok=True)
        p.check(p.path('.automod/automod.just').exists(), 'just: automod.just')
        p.check('automod-objects:' in p.read('.automod/automod.just'), 'just: an objects rule')
        p.write('justfile', "import '.automod/automod.just'\n\ndemo: automod-unity\n"
                "    cc -o demo " + " ".join(GROUPS) + "\n")
        first = p.run(['just', 'demo'])
        p.check(p.output('demo') == '4', 'just: the program should print 4')
        p.check(compiles(first.stdout + first.stderr) == len(GROUPS), f'just: the first build compiles {len(GROUPS)} groups')
        second = p.run(['just', 'demo'])
        p.check(compiles(second.stdout + second.stderr) == 0, 'just: nothing changed, so nothing compiles')
        time.sleep(1)
        p.path('app.c').touch()
        third = p.run(['just', 'demo'])
        p.check(compiles(third.stdout + third.stderr) == 1, 'just: one source touched, one object compiled')
        p.note('build: just ok')
    else:
        p.note('build: just not installed, skipped')

    if tool('meson'):
        p.write('automod.conf', 'out=mod.h\n' + UNITY + 'build=meson\n')
        p.hub(*SOURCE)
        p.check(p.path('.automod/meson/meson.build').exists(), 'meson: .automod/meson/meson.build')
        p.write('meson.build', "project('automod_build', 'c', default_options: ['c_std=gnu11'])\n"
                "subdir('.automod/meson')\nexecutable('demo', dependencies: dependency('automod'))\n")
        p.run(['meson', 'setup', 'mbuild'])
        p.run(['meson', 'compile', '-C', 'mbuild'])
        p.check(p.output('mbuild/demo') == '4', 'meson: the program should print 4')
        p.note('build: meson ok')
    else:
        p.note('build: meson not installed, skipped')

    # a meson file of the user's is never replaced, and the run stops before it writes anything
    p.write('automod.conf', 'out=mod.h\n' + UNITY + 'build=meson\n')
    p.write('.automod/meson/meson.build', '# mine\n')
    p.hub(*SOURCE, ok=False)
    p.check(p.read('.automod/meson/meson.build') == '# mine\n', 'a meson file of the user\'s is kept')
    p.note('build: a meson file of the user\'s is kept')

    p.write('automod.conf', 'out=mod.h\n' + UNITY + 'build=json\n')
    p.write('.automod/deps.mk', '# my own deps file\n')
    p.hub(*SOURCE)
    p.check(p.path('.automod/automod.json').exists(), 'json is written')
    p.check(not p.path('.automod/automod.ninja').exists(), 'ninja is dropped')
    p.check(not p.path('.automod/automod.cmake').exists(), 'cmake is dropped')
    p.check(p.read('.automod/deps.mk').rstrip('\n') == '# my own deps file', 'a user\'s deps.mk stays')
    p.note('build: a format that\'s dropped is removed, a user file stays')

    for bad in ['build=make,autotools', 'build=', 'dispatch=maybe', 'typedefs=nope']:
        p.write('automod.conf', f'out=mod.h\n{bad}\n')
        p.hub(*SOURCE, ok=False)
    p.write('automod.conf', 'out=mod.h\nbuild=make,,json\n')
    p.hub(*SOURCE, ok=True)
    p.note('build: bad values are errors')

    # a file names at most 32 modules: a longer list is refused, not a header that won't compile
    q = harness.Project(None, 'build-cap')
    for i in range(1, 34):
        q.write(f'm{i}.c', f'#define module m{i}\n#include "mod.h"\nint m{i}_f(void) {{ return 1; }}\n')
    names = ', '.join(f'm{i}' for i in range(1, 34))
    q.write('many.c', f'#define module many\n#define import ({names})\n#include "mod.h"\n')
    q.write('automod.conf', 'out=mod.h\n')
    r = q.hub(*[f'm{i}.c' for i in range(1, 34)], 'many.c', ok=False)
    p.check('at most 32 modules' in r.stdout + r.stderr, 'a list over 32 should say so')
    p.note('build: an import list over 32 is refused')
