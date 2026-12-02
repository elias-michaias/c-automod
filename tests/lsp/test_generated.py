"""`automod lsp` on the macros a template generates (tests/lsp/generated): go-to-definition on the
template's name, on a constructor's macro NAME(T), and on a function's own curried macro NAME(A, B) with
its owner's and its own type arguments, each lands on the line of the template that defines it, not in mod.h. The
instance and its CMOD_I_ macros are checked too, since a name in mod.h can be the one the editor asks
about."""
from client import Server, check_definition

PROJECT = 'tests/lsp/generated'


def run(p):
    s = Server(p.dir)
    texts = {n: p.read(n) for n in ('option.c', 'app.c')}
    check_definition('option (the template macro)', s.definition('app.c', 'option(int) a', 'option'),
                     'option.c', '#define template option, (T: type)', texts)
    check_definition('option_none (the constructor macro)',
                     s.definition('app.c', 'option_none(int)()', 'option_none'),
                     'option.c', 'option_none(T)(void)', texts)
    check_definition('option_map (the curried macro)',
                     s.definition('app.c', 'option_map(int, int)(&a', 'option_map'),
                     'option.c', 'option(U) option_map(T, U)(', texts)
    check_definition('option_map on its second call (the same macro)',
                     s.definition('app.c', 'option_map(int, int)(&b', 'option_map'),
                     'option.c', 'option(U) option_map(T, U)(', texts)
    check_definition('option_int (the typedef of the struct it names)',
                     s.definition('app.c', 'option_int copy', 'option_int'),
                     'option.c', 'struct option(T) {', texts)
    s.close()
