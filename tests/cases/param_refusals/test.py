"""Templates that must be rejected: each file below breaks one rule of templates,
and each must fail the hub. The gen command doesn't build templates at all. Most of
these rules are for the `#define template` form, which still declares a template with
its parameter kinds; the rules for a template declared by its head are in head_refusals."""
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
    (['old_module_params.c'], 'a type parameter needs #define template'),
    (['sig_template.c'], 'a signature parameter needs #define module'),
    (['mixed_params.c'], 'a parameter list is all types'),
    (['template_no_params.c'], 'a template needs parameters'),
    (['explicit_wrong_param.c'], "'vec_new' lists U in its type list, but its head doesn't use it"),
    (['explicit_wrong_name.c'], "a function with explicit type arguments must start with the template's name"),
    (['tpl.c', 'bare_tag.c'], "'vec' is a template: write its own type as vec(params)"),
    (['tpl.c', 'bare_type.c'], "'vec' is a template: write its own type as vec(params)"),
]


def run(p):
    for f in harness.case('param_refusals', 'bad').glob('*.c'):
        p.write(f.name, f.read_text())
    for files in REJECTED:
        p.hub(*files, ok=False)
    for files, msg in REFUSED_WITH:
        p.hub(*files, ok=False, msg=msg)
    p.run([harness.EXE, 'gen', '-o', 'gen_out', 'tpl.c'], ok=False)
