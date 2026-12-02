"""Templates that must be rejected: each file below breaks one rule of templates, and each must fail the hub.
The gen command doesn't build templates at all. A template is declared by its head or by its functions' type
lists, so the rules here are about those. A #define template is for a template with no type of its own (a trait's
macro), and it can't have a head of its name, as macro_head.c shows."""
import harness

REJECTED = [
    ['badtpl.c'],
    ['tpl.c', 'arity.c'],
    ['tpl.c', 'compound.c'],
    ['tpl.c', 'clash.c', 'collide.c'],
    ['tpl.c', 'oldsyntax.c'],
    ['tpl.c', 'paren_import.c'],
    ['tpl.c', 'noimport.c'],
    ['tpl.c', 'usage.c'],
    ['macroname.c'],
]

# each is refused with its own message
REFUSED_WITH = [
    (['explicit_wrong_param.c'], "'vec_new' lists U in its type list, but its head doesn't use it"),
    (['explicit_wrong_name.c'], "a function with explicit type arguments must start with the template's name"),
    (['bare_tag.c'], "'vec' is a template: write its own type as vec(params)"),
    (['bare_type.c'], "'vec' is a template: write its own type as vec(params)"),
    (['decorator.c'], "#define template is for a module's macros: write #define module first"),
    (['macro_head.c'], 'a template declared with #define template has no type, and its head declares one'),
]


def run(p):
    for f in harness.case('param_refusals', 'bad').glob('*.c'):
        p.write(f.name, f.read_text())
    for files in REJECTED:
        p.hub(*files, ok=False)
    for files, msg in REFUSED_WITH:
        p.hub(*files, ok=False, msg=msg)
    p.run([harness.EXE, 'gen', '-o', 'gen_out', 'tpl.c'], ok=False)
