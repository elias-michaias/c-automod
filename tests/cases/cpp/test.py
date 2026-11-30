"""The c99 example with --cpp=cc: the system preprocessor does the expansion, not automod's own."""
PROJECT = 'tests/cases/c99'
FILES = ['vec.c', 'geom_seg.c', 'geom_pt.c', 'math_a.c', 'math_b.c', 'counter.c', 'stats.c',
         'mac.c', 'app.c', 'main.c']


def run(p):
    p.hub('--cpp=cc', *FILES)
    objs = []
    for f in FILES:
        p.cc('-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-O2', '-I.', '-c', f, '-o', f[:-2] + '.o')
        objs.append(f[:-2] + '.o')
    p.link('app', objs)
    p.output('app')
