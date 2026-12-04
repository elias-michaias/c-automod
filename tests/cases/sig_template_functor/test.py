"""A functor whose signature parameter requires a template. Bag(C: Container) uses C_box(int); applied to vec, C_box
is vec_box, which vec declares, so VecBag_total is 2 + 3 = 5. Applied to a module without the template, the call is
refused, at the application, and that refusal is in bad/, a project of its own."""
import harness

PROJECT = None


def run(p):
    for f in ['container.c', 'vec.c', 'bag.c', 'app.c']:
        p.write(f, harness.case('sig_template_functor', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub('container.c', 'vec.c', 'bag.c', 'app.c')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.link('demo', ['app.o'])
    p.check(p.output('demo').strip() == '5', 'the program should print 5')
    r = harness.Project(harness.case('sig_template_functor', 'bad'), 'functor-template-refused')
    r.hub('container.c', 'plain.c', 'bag.c', 'app.c', ok=False,
          msg="plain does not define the template 'plain_box' (required by Container)")
    p.note('Bag applied to a module without the template is refused')
