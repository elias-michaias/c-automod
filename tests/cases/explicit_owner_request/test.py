"""explicit_owner_request: without dispatch, a call that names its owner, option_map(int, float), requests
the owner too. The program never writes option(int) except in that call, and the call makes it: the
header has the instance, and the program prints 17."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    p.hub('option.c', 'app.c', 'run.c')
    p.check('typedef struct option_int option_int;' in p.read('mod.h'),
            'the header should declare option_int, which only the call names')
    for f in ['app.c', 'run.c']:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'run.o'])
    p.check(p.output('demo') == '17', 'explicit_owner_request should print 17')
