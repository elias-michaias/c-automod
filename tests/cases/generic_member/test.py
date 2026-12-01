"""generic_member: a member function of a module that takes only its own type argument, box_get(U), has
no owner. Each explicit argument makes a copy named by the function and the argument (box_get_int, box_get_float),
so the program needs no dispatch. The program prints 9: 7 from box_get(int) and 2 from box_get(float), under
every combination of unity, fragments, and templates."""
import itertools
import os
import shutil

import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    # the sources in LF, then in CRLF, as a Windows checkout has them: the same results
    for eol in ['\n', '\r\n']:
        for f in ['box.c', 'app.c', 'run.c']:
            p.write(f, p.read(f).replace('\r\n', '\n').replace('\n', eol))
        for unity, fragments, templates in itertools.product(['off', 'on'], ['off', 'on'], ['inline', 'source']):
            shutil.rmtree(p.path('.automod'), ignore_errors=True)
            for f in ['mod.h', 'demo']:
                if p.path(f).exists():
                    p.path(f).unlink()
            p.write('automod.conf', f'out=mod.h\nunity={unity}\nfragments={fragments}\ntemplates={templates}\n'.replace('\n', eol))
            p.hub('box.c', 'app.c', 'run.c')
            name = f'unity={unity} fragments={fragments} templates={templates}'
            if unity == 'on':
                objs = ['.automod/unity/group0.c']
            else:
                objs = ['app.c', 'run.c', '.automod/units/box.c']
                if templates == 'source':
                    objs += sorted(f'.automod/gen/{f}' for f in os.listdir(p.path('.automod/gen')))
            built = []
            for src in objs:
                o = src.replace('/', '_') + '.o'
                p.cc(*FLAGS, '-c', src, '-o', o)
                built.append(o)
            p.link('demo', built)
            p.check(p.output('demo') == '9', f'{name}: generic_member should print 9')
