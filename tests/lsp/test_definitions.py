"""`automod lsp` on the c99 example: go-to-definition on each kind of name lands on the line that defines
it, and not in mod.h. Then an unsaved edit: a new function in vec.c, used from app.c, with nothing
saved, reaches the definition and the regenerated header."""
from client import Server, check_definition, find_line, header_text

PROJECT = 'tests/cases/c99'


def run(p):
    s = Server(p.dir)
    p.check(p.path('mod.h').exists(), 'the header was not generated')
    s.open('app.c')
    app = p.read('app.c')
    check_definition('math_f', s.definition('app.c', 'math_f()', 'math_f'), 'math_a.c', 'int math_f')
    check_definition('vec2_make', s.definition('app.c', 'vec2_make(1, 2)', 'vec2_make'), 'vec.c', 'vec2_make')
    check_definition('Pt', s.definition('app.c', 'Pt p =', 'Pt'), 'geom_pt.c', 'struct Pt')
    check_definition('pt_manhattan', s.definition('app.c', 'pt_manhattan(p)', 'pt_manhattan'),
                     'geom_pt.c', 'pt_manhattan')
    check_definition('VEC2_ZERO', s.definition('app.c', 'VEC2_ZERO', 'VEC2_ZERO'), 'vec.c', 'define VEC2_ZERO')

    vec_new = p.read('vec.c') + '\nint vec2_unsaved(void) {\n    return 42;\n}\n'
    s.change('vec.c', vec_new)
    lines = app.split('\n')
    lines.insert(find_line(app, 'pt_from_vec(a)') + 1, '  int unsaved = vec2_unsaved();')
    app_new = '\n'.join(lines)
    s.change('app.c', app_new)
    check_definition('vec2_unsaved (unsaved buffers)',
                     s.definition('app.c', 'vec2_unsaved()', 'vec2_unsaved', text=app_new),
                     'vec.c', 'int vec2_unsaved', texts={'vec.c': vec_new, 'app.c': app_new})
    p.check('vec2_unsaved' in header_text(p.path('mod.h')), 'the regenerated header is missing the unsaved declaration')
    s.close()
