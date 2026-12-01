"""param_typedef: a parameter's editor default can be a private typedef, `typedef int T;`, which names
the parameter without the template's prefix. The instances don't copy it, so the header has no
typedef of a parameter, and the program prints 5. The template file parses on its own."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    p.hub('pair.c', 'app.c', 'run.c')
    header = p.read('mod.h')
    p.check('typedef int int' not in header and 'typedef int T' not in header,
            'the header should not copy the parameters\' typedefs')
    p.cc(*FLAGS, '-fsyntax-only', 'pair.c')
    for f in ['app.c', 'run.c']:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'run.o'])
    p.check(p.output('demo') == '5', 'param_typedef should print 5')
