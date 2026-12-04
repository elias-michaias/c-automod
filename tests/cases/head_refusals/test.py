"""Declarations of templates without a decorator. A declaration belongs to the template it names, as its name or the
prefix of its name. One that names two templates is refused (two.c: two_mix names two and other), and so is a
function that uses a template's parameter in its head without naming its type list (noname.c: helper). A function whose
signature names a template's type, such as sig_ref, has the parameter in its signature the same way (sig.c: sig_len)."""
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
    refused('head-sig', ['sig.c'], "'sig_len' has sig_ref in its signature, which depends on the template's parameter")
    p.note('a declaration naming two templates, a parameter used without a template, and a signature that names a template type without its type list are refused')
