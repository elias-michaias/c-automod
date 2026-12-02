"""Several templates in one module. shapes.c declares option(T), pair(T), and CPtr(U), each from its own
declaration, and a module's templates come with it: app imports shapes, and gets all of them. The values are
worked out by hand: option_some gives 21, pair_sum of {3, 4} is 7, and *p is the option's 21. A typedef of the
same name with different parameters is refused, and that refusal is in bad/, a project of its own."""
import harness

PROJECT = None
INSTANCES = ['option_int', 'pair_int', 'pair_int_sum', 'CPtr_int']
EXPECT = '21 7 21'


def run(p):
    for f in ['shapes.c', 'app.c']:
        p.write(f, harness.case('several_templates', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub('shapes.c', 'app.c')
    header = p.read('mod.h')
    for name in INSTANCES:
        p.check(name in header, f'the header should have {name}')
    p.cc('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.', '-c', 'app.c', '-o', 'app.o')
    p.link('demo', ['app.o'])
    p.check(p.output('demo').strip() == EXPECT, f'the program should print {EXPECT!r}')
    r = harness.Project(harness.case('several_templates', 'bad'), 'several-refused')
    r.hub('clash.c', ok=False, msg='a template is declared twice with different parameters')
    p.note('shapes has three templates; a second declaration of one name with other parameters is refused')
