"""export: re-exports, built and run as its README says. The README explains the editor experiments."""


def run(p):
    p.hub('geom.c', 'shapes.c', 'report.c', 'stack.c', 'app.c', 'run.c')
    objs = []
    for f in ['geom', 'shapes', 'report', 'stack', 'app', 'run']:
        p.cc('-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f + '.c', '-o', f + '.o')
        objs.append(f + '.o')
    p.link('demo', objs)
    p.check(p.output('demo') == '25 1 2 1', 'export should print "25 1 2 1"')
