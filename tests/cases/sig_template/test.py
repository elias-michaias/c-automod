"""A signature can require a template. container.c's Container_box(T) is required, by the suffix rule, as
the module's vec_box(T): a module that asserts Container declares a template vec_box with one parameter. vec
declares it, and app uses it: the program prints 5. A module that asserts Container without it is refused,
and that refusal is in bad/, a project of its own."""
import harness

PROJECT = None


def run(p):
    for f in ['container.c', 'vec.c', 'app.c']:
        p.write(f, harness.case('sig_template', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub('container.c', 'vec.c', 'app.c')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.link('demo', ['app.o'])
    p.check(p.output('demo').strip() == '5', 'the program should print 5')
    r = harness.Project(harness.case('sig_template', 'bad'), 'sig-template-refused')
    r.hub('container.c', 'plain.c', ok=False, msg="plain does not define the template 'plain_box' (required by Container)")
    k = harness.Project(harness.case('sig_template', 'bad'), 'sig-template-kind')
    k.hub('container.c', 'ubox.c', ok=False, msg='ubox_box is a union, but Container asks for a struct')
    p.note('a module that asserts a signature with a template needs the template by the suffix rule, of its kind')
