"""templates=source: each instance is a <name>.c file in .automod/gen (gen= in automod.conf names
another folder inside .automod), compiled once and linked. The header declares its functions, and
includes the instance's fragment. Switching back to templates=inline removes the files."""
from harness import has_line


def run(p):
    p.hub('vec.c', 'app.c', 'main.c')
    p.check(p.path('.automod/gen/vec_int.c').exists(), 'the instance should be a source in .automod/gen')
    p.check('#include ".automod/mods/vec_int.h"' in p.read('mod.h'), 'the header includes the instance\'s fragment')
    p.check(has_line(p.read('.automod/mods/vec_int.code.h'), 'int vec_int_push(struct vec_int *v, int x);'),
            'the code fragment declares the function')
    p.check('static inline' not in p.read('mod.h') + p.read('.automod/mods/vec_int.h') + p.read('.automod/mods/vec_int.code.h'), 'no inline code')
    p.check(not p.path('vec_int.c').exists(), 'the source is in .automod/gen, not beside the headers')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', '.automod/gen/vec_int.c', '-o', 'vec_int.o')
    for f in ['app.c', 'main.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['vec_int.o', 'app.o', 'main.o'])
    p.check(p.output('demo') == '4', 'the program should print 4: 2 from vec_int_size, 2 from a const pointer typedef')
    p.write('automod.conf', 'out=mod.h\ntemplates=source\ngen=src\n')
    p.hub('vec.c', 'app.c', 'main.c')
    p.check(p.path('.automod/src/vec_int.c').exists(), 'gen= names the folder of the sources, in .automod')
    p.write('automod.conf', 'out=mod.h\ntemplates=inline\ngen=src\n')
    p.hub('vec.c', 'app.c', 'main.c')
    p.check(not p.path('.automod/src/vec_int.c').exists(), 'inline removes the sources')
