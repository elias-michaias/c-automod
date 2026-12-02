"""fragments: off (the default) keeps each module's text in mod.h, with signatures in .automod/mods.
on puts the text in .automod/mods/<name>.h, which mod.h includes under the module's gate. Switching
back removes the fragments."""
from harness import has_line

PROJECT = 'tests/cases/source'


def run(p):
    p.write('automod.conf', 'out=mod.h\ntemplates=source\n')
    p.hub('vec.c', 'app.c', 'main.c')
    mod_h = p.read('mod.h')
    p.check(has_line(mod_h, 'int vec_int_push(struct vec_int *v, int x);'), 'off: the header declares the instance')
    p.check('#include ".automod/mods/' not in mod_h, 'off: the header includes no fragment')
    p.check(p.path('.automod/mods/vec_int.pub.sig').exists(), 'off: the signature is in .automod/mods')
    p.check(not p.path('.automod/mods/vec_int.h').exists(), 'off: there is no fragment')
    p.check('.automod/mods/vec_int.pub.sig' in p.read('.automod/deps.mk'), 'off: deps.mk names the signature')
    p.note('fragments off: ok')

    p.write('automod.conf', 'out=mod.h\ntemplates=source\nfragments=on\n')
    p.hub('vec.c', 'app.c', 'main.c')
    mod_h = p.read('mod.h')
    p.check('#include ".automod/mods/vec_int.h"' in mod_h, 'on: the header includes the fragment')
    p.check('int vec_int_push(struct vec_int *v, int x);' not in mod_h, 'on: the text is not in the header')
    p.check(has_line(p.read('.automod/mods/vec_int.code.h'), 'int vec_int_push(struct vec_int *v, int x);'),
            'on: the code fragment holds the text')
    p.check(p.read('.automod/mods/vec_int.h').startswith('/* automod: fragment of mod.h,'), 'on: the fragment is marked')
    p.check('.automod/mods/vec_int.h' in p.read('.automod/deps.mk'), 'on: deps.mk names the fragment')
    p.check('pub.sig' not in p.read('.automod/deps.mk'), 'on: deps.mk names no signature')
    p.check(not p.path('.automod/mods/vec_int.pub.sig').exists(), 'on: no signature is written')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', '.automod/gen/vec_int.c', '-o', 'vec_int.o')
    for f in ['app.c', 'main.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['vec_int.o', 'app.o', 'main.o'])
    p.check(p.output('demo') == '4', 'on: the program should print 4')
    p.note('fragments on: ok')

    p.write('automod.conf', 'out=mod.h\ntemplates=source\n')
    p.hub('vec.c', 'app.c', 'main.c')
    p.check(not p.path('.automod/mods/vec_int.h').exists(), 'switching back removes the fragment')
    p.check(p.path('.automod/mods/vec_int.pub.sig').exists(), 'switching back writes the signature')
    p.check(has_line(p.read('mod.h'), 'int vec_int_push(struct vec_int *v, int x);'),
            'switching back puts the text in the header')
