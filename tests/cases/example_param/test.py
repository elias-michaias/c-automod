"""example/param: templates with dispatch. vec(T) is instantiated twice, and each file that
uses an instance compiles its own copy from mod.h. The template itself is not compiled."""
PROJECT = 'example/param'


def run(p):
    p.hub('vec.c', 'app.c', 'run.c', 'foo.c')
    for f in ['app.c', 'run.c', 'foo.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('app_demo', ['run.o', 'app.o', 'foo.o'])
    p.check(p.output('app_demo') == '3', 'example/param should print 3')
