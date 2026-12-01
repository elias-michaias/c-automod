"""explicit_ctor: NAME(T)(params) in a template declares a function whose explicit type argument
is the template's parameter. The generated NAME(T) macro makes vec_new(int)() the instance's
vec_int_new(). The template file also parses on its own, through the generated header."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    p.hub('vec.c', 'app.c', 'run.c')
    p.check(harness.has_line(p.read('mod.h'), '#define CMOD_I_vec_new(T) vec_##T##_new'),
            'the header defines the constructor macro')
    p.cc(*FLAGS, '-fsyntax-only', 'vec.c')
    for f in ['app.c', 'run.c']:
        p.cc(*FLAGS, '-c', f, '-o', f[:-2] + '.o')
    p.link('demo', ['app.o', 'run.o'])
    p.check(p.output('demo') == '5', 'explicit_ctor should print 5')
