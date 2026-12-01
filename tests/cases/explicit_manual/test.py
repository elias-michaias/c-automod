"""explicit_manual: a template function with its own type argument, option_map(U)(...). Each call site
names the type (option_map(float)), the hub makes one copy per owner instance and per type named, and
dispatch picks the owner from the value. The copies import their owner and the instances they call, so
option(float) comes before the copy that returns it. The program prints 20: 14 from the int copy, 3 from the float
copy, 0 from an empty option_some, and 3 from option_get."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    p.hub('option.c', 'app.c', 'run.c')
    p.cc(*FLAGS, '-fsyntax-only', 'option.c')
    for f in ['app.c', 'run.c']:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'run.o'])
    p.check(p.output('demo') == '20', 'explicit_manual should print 20')
