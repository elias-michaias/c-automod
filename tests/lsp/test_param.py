"""`automod lsp` over a parametric-module project (tests/lsp/param): an unsaved edit to the template
reaches its instances, and definitions of instance names point at the template, not at a generated
file. A stale instance source from an older run is pruned when the server starts."""
from client import Server, check_definition, header_text

PROJECT = 'tests/lsp/param'


def run(p):
    p.write('.automod/gen/vec_gone.c', '/* automod: instance for mod.h, generated: do not edit */\n')
    s = Server(p.dir)
    header = header_text(p.path('mod.h'))
    p.check('vec_push_int' in header and 'vec_size_cstr' in header, 'instances missing from header')
    p.check(not p.path('vec_int.c').exists(), 'instances are in the header: no source is written')
    p.check(not p.path('.automod/gen/vec_gone.c').exists(), 'the server should prune a stale instance source')

    texts = {n: p.read(n) for n in ('vec.c', 'app.c')}
    app = texts['app.c']
    check_definition('vec (the generated macro)', s.definition('app.c', 'vec(int) a', 'vec'),
                     'vec.c', 'struct vec(T)', texts)
    check_definition('vec_push_int', s.definition('app.c', 'vec_push_int(&a, 1)', 'vec_push_int'),
                     'vec.c', 'int vec_push', texts)

    vec_new = texts['vec.c'] + '\nint vec_extra(T)(const struct vec(T) *v) { return v->len + 100; }\n'
    call_line = next(l for l in app.split('\n') if 'vec_push_int(&a, 1)' in l)
    indent = call_line[:len(call_line) - len(call_line.lstrip())]
    app_new = app.replace(call_line, indent + 'vec_extra_int(&a);\n' + call_line)
    texts['vec.c'] = vec_new
    texts['app.c'] = app_new
    s.change('vec.c', vec_new)
    s.change('app.c', app_new)
    p.check('vec_extra_int' in header_text(p.path('mod.h')), 'the unsaved template edit did not reach the header')
    check_definition('vec_extra_int (unsaved template)',
                     s.definition('app.c', 'vec_extra_int(&a)', 'vec_extra_int', text=app_new),
                     'vec.c', 'int vec_extra', texts)

    # an unsaved edit to the instance line: a new instance appears in the header
    app_inst = app_new.replace('int app_run(void) {', 'int app_run(void) {\n    struct vec(long) lg = {{0}, 0};')
    texts['app.c'] = app_inst
    s.change('app.c', app_inst, 3)
    p.check('vec_size_long' in header_text(p.path('mod.h')), 'the unsaved template call did not reach the header')
    p.note('unsaved template call adds vec_long to the header')
    s.close()
