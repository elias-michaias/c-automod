"""Parametric modules that must be rejected: each file below breaks one rule of templates,
and each must fail the hub. The gen command doesn't build templates at all."""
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


def run(p):
    for files in REJECTED:
        p.hub(*files, ok=False)
    p.run([harness.EXE, 'gen', '-o', 'gen_out', 'tpl.c'], ok=False)
