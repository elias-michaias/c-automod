"""hkt: a higher-kinded parameter. user, (f: type) takes a type constructor: user(option) and
user(result) hold f(int), which is option_int and result_int. The templates are not compiled."""


def run(p):
    p.hub('option.c', 'result.c', 'user.c', 'app.c', 'run.c')
    for f in ['app.c', 'run.c']:
        p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
    p.link('hkt_demo', ['run.o', 'app.o'])
    p.check(p.output('hkt_demo') == '12', 'hkt should print 12')
