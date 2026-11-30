"""c99: a plain project of several files, built in strict C99 with -Wpedantic, and run. It's the
example to read after quickstart."""
FILES = ['vec.c', 'geom_seg.c', 'geom_pt.c', 'math_a.c', 'math_b.c', 'counter.c', 'stats.c',
         'mac.c', 'app.c', 'main.c']
FLAGS = ['-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-O2', '-I.']


def run(p):
    p.hub(*FILES)
    objs = []
    for f in FILES:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
        objs.append(f[:-2] + '.o')
    p.link('app', objs)
    p.output('app')
