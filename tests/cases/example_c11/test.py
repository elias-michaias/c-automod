"""example/c11: the same project in typedefs=c11 mode, where the header repeats identical
typedefs. C11 allows the repeat; as C99 clang rejects it (see doc/language.md)."""
PROJECT = 'example/c11'
FILES = ['vec.c', 'geom_seg.c', 'geom_pt.c', 'math_a.c', 'math_b.c', 'counter.c', 'stats.c',
         'mac.c', 'app.c', 'main.c']
FLAGS = ['-std=c11', '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-O2', '-I.']


def run(p):
    p.hub(*FILES)
    objs = []
    for f in FILES:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
        objs.append(f[:-2] + '.o')
    p.link('app', objs)
    p.output('app')
