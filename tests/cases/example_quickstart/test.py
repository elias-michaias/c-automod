"""The quick start in README.md, built and run as written: one template, two instances, and
the dispatching vec_push. Only main.c is compiled, since a template's file isn't a program."""
PROJECT = 'example/quickstart'


def run(p):
    p.hub('vec.c', 'main.c')
    p.cc('-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-o', 'app', 'main.c')
    p.check(p.output('app') == '2 ints, 1 doubles, first 3', 'quick start output')
