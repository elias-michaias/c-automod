"""xmake: the build=xmake file, a rule for xmake targets whose sources are automod modules. The rule
runs the hub before the target's sources compile, so a plain `xmake` builds what the sources say: the
module files, the units the hub makes from them, and the generic instances it generates. It takes the
sources from the json file it asks the hub for (--build=json), so a target compiles every object and no
file the source says nothing about. The rule lives in a package's rules folder, so a package that ships
automod code gives its users `add_rules("@automod/automod")`. The quickstart's program prints what it
does in the README, an edit reaches the next build without a clean, and the json names the files each
object is made from."""
import json
import os
import shutil
import subprocess

import harness

PROJECT = None
EXPECTED = '1 1 7\n2 ints, 1 doubles, largest 4\n2 distinct'

REPO = '''add_repositories("local-repo %s")
add_requires("automod")

target("app")
    set_kind("binary")
    add_packages("automod")
    add_rules("@automod/automod")
    add_files("*.c")
'''

XMAKE = '''-- automod: the package of automod code. Its rules folder is what a target adds as a rule.
package("automod")
    set_kind("library", {headeronly = true})

    on_install(function (package)
        os.cp(path.join(package:scriptdir(), "rules"), package:installdir())
        os.cp(path.join(package:scriptdir(), "xmake.lua"), package:installdir())
    end)
'''


QUICKSTART = sorted(f.name for f in harness.case('quickstart').glob('*.c'))


def copy(p, *names):
    for name in names:
        p.write(name, harness.case('quickstart', name).read_text())


def run(p):
    xmake = shutil.which(os.environ.get('XMAKE', 'xmake'))
    if not xmake:
        raise harness.Skip("xmake isn't installed")
    for name in QUICKSTART:
        copy(p, name)
    # the hub writes the rule for build=xmake; the rule asks for the json file itself
    p.write('automod.conf', 'out=mod.h\nbuild=xmake\n')
    p.hub(*QUICKSTART)
    rule = p.read('.automod/xmake/rules/automod.lua')
    p.check('rule("automod")' in rule, 'the hub should write the xmake rule')
    p.path('repo/packages/a/automod/rules').mkdir(parents=True)
    p.write('repo/packages/a/automod/xmake.lua', XMAKE)
    p.write('repo/packages/a/automod/rules/automod.lua', rule)
    # the rule finds the hub in PATH, as a user's build does
    os.environ['PATH'] = str(harness.REPO) + os.pathsep + os.environ.get('PATH', '')
    p.write('xmake.lua', REPO % p.path('repo'))
    xmake = [xmake]

    p.run(xmake + ['f', '-y'])
    p.run(xmake)
    got = p.output('build/linux/x86_64/release/app')
    p.check(got == EXPECTED, f'xmake should build the quickstart, which prints {EXPECTED!r}, got {got!r}')
    p.note('xmake builds the quickstart')

    # xmake builds every object the hub's json names, and each name it comes from is the module file
    data = json.loads(p.read('.automod/automod.json'))
    p.check(data['objects'], 'the rule asked the hub for the json build file')
    made = subprocess.run(['find', str(p.path('build')), '-name', '*.o'], capture_output=True, text=True).stdout
    for o in data['objects']:
        p.check(os.path.basename(o['source']) + '.o' in made, f'{o["source"]} should be built')
    for o in data['objects']:
        p.check(o['from'], f'{o["source"]} should name the source it is made from')

    # an edit reaches the next build, with no clean and no config step
    text = p.read('even.c').replace('n == 0 ? 1 :', 'n == 0 ? 1 + 0 :')
    p.write('even.c', text)
    p.run(xmake)
    got = p.output('build/linux/x86_64/release/app')
    p.check(got == EXPECTED, f'an edit should reach the next build, got {got!r}')
    p.note('an edit reaches the next xmake build')

    # the rule's options: the hub's binary and the module files it takes
    p.write('xmake.lua', REPO.replace('add_files("*.c")',
                                      'add_files("*.c")\n    set_values("automod", %r)\n'
                                      '    set_values("automod.files", "even.c odd.c *.c")' % harness.EXE) % p.path('repo'))
    p.run(xmake + ['f', '-y'])
    p.run(xmake)
    got = p.output('build/linux/x86_64/release/app')
    p.check(got == EXPECTED, f'set_values should build the quickstart too, got {got!r}')
    p.note('set_values: the hub and the module files are the target\'s choice')

    # unity: the groups the hub writes are what xmake compiles
    p.write('xmake.lua', REPO % p.path('repo'))
    shutil.rmtree(p.path('.automod'))
    p.write('automod.conf', 'out=mod.h\nunity=on\nunity_group=4\n')
    p.run(xmake + ['f', '-y'])
    p.run(xmake)
    got = p.output('build/linux/x86_64/release/app')
    data = json.loads(p.read('.automod/automod.json'))
    p.check(data['unity_objects'], 'unity=on: the json should name the unity groups')
    p.check(got == EXPECTED, f'unity=on should build the quickstart, got {got!r}')
    p.note('unity=on: the groups build and the program prints what it should')

    # the monomorphized build's own build file, where each dispatch call is a direct call
    shutil.rmtree(p.path('.automod'))
    shutil.rmtree(p.path('.xmake'), ignore_errors=True)
    p.write('automod.conf', 'out=mod.h\nbuild=xmake\ndispatch=builtin\nmonomorphize=on\n')
    p.run(xmake + ['f', '-y'])
    p.run(xmake)
    got = p.output('build/linux/x86_64/release/app')
    p.check(got == EXPECTED, f'the monomorphized build should print what the builtin one does, got {got!r}')
    # the monomorphized build's own build file, not the builtin one's
    mono = json.loads(p.read('.automod/mono/automod.json'))
    root = json.loads(p.read('.automod/automod.json'))
    p.check(mono['objects'] != root['objects'], 'the rule should use the monomorphized build file')
    p.note('the monomorphized build builds and prints what it should')

    # a failure is the hub's own message: the rule runs it again with its output shown
    shutil.rmtree(p.path('.automod'))
    shutil.rmtree(p.path('.xmake'), ignore_errors=True)
    p.write('bad.c', '#define module bad\n#include "mod.h"\n// -- private\ntypedef int T;\n'
            'struct box(T) { T v; };\nstruct box(T, U) { T v; };\n')
    p.write('automod.conf', 'out=mod.h\n')
    p.run(xmake + ['f', '-y'], ok=False, msg='bad.c')
