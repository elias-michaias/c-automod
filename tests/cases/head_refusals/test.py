"""Declarations of templates without a decorator. A declaration belongs to the template it names, as its name or the
prefix of its name. One that names two templates is refused (two.c: two_mix names two and other), and so is a
function that uses a template's parameter in its head without naming its type list (noname.c: helper)."""
import harness

PROJECT = None


def refused(name, files, msg):
    r = harness.Project(None, name)
    for f in files:
        r.write(f, harness.case('head_refusals', 'bad', f).read_text())
    r.write('automod.conf', 'out=mod.h\n')
    r.hub(*files, ok=False, msg=msg)


def run(p):
    refused('head-two', ['two.c'], 'a declaration names two templates')
    refused('head-noname', ['noname.c'], "'helper' uses the template's parameter in its head but has no type list")
    p.note('a declaration naming two templates, and a parameter used without a template, are both refused')
