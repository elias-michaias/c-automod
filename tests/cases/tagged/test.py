"""Tagged unions in the Rust style: option(T) and result(T, E), with match as a switch on the tag, and the
combinators map, map_err, and_then, unwrap_or, and from_option.

Each type is a struct with a tag enum and a union of its variants. The tag enum is shared by every instance,
so one enum serves all of them. list(T) is recursive, with list_find returning an option. parse is a plain
module, and it uses the types as a caller would: parse_digits returns a result, parse_sum is the ? of Rust
written out, and parse_checked chains and_then.

app_explicit calls every function with its explicit type arguments. app_dispatch calls the same functions
through their dispatch symbols wherever the hub makes one. A call the analyzer can't type stays explicit, and
the test says so. Both must agree with each other and with the values worked out by hand.
"""
import harness

PROJECT = None
MODULES = ['option.c', 'result.c', 'list.c', 'parse.c', 'app.c', 'run.c']
# app_explicit, by hand: is_ok 1, unwrap 123, Err 20 (BAD_CHAR), Err 10 (EMPTY), 12 + 30, Err 20, map 42 * 2,
# map_err gives the code 10 / 10, parse_checked 5, Err 30 (ZERO), a list of 3, find 12, none -1, and_then 12 / 2,
# from_option None to Err 10, unwrap_or 99, option_map 12 * 2, handle Err as -10, handle Ok as 42
# the constructors: some 21, none is not some, ok 7, err 20, from_option of None with ZERO is err 30;
# the dispatch forms take the types they can't read from the arguments first: option_none_(int), result_ok_(parse_err_t)
EXPECT = [1, 123, 20, 10, 42, 20, 84, 1, 5, 30, 3, 12, -1, 6, 10, 99, 24, -10, 42, 21, 0, 7, 20, 30]
INSTANCES = ['option_int', 'option_int_and_then_int', 'option_int_map_int', 'list_int',
             'result_int_int', 'result_int_parse_err_t', 'result_int_parse_err_t_map_int',
             'result_int_parse_err_t_map_err_int', 'result_int_parse_err_t_and_then_int']
MODES = [('off', 'out=mod.h\ndispatch=off\n', MODULES),
         ('c11', 'out=mod.h\ndispatch=c11\n',
          ['app.c', 'run.c', 'parse.c', 'list.c', 'result.c', 'option.c']),
         ('builtin', 'out=mod.h\ndispatch=builtin\n', MODULES)]


def run(p):
    if not harness.TYPES_PASS:
        raise harness.Skip("needs the types pass, which runs on POSIX systems only")
    for mode, conf, order in MODES:
        q = harness.Project(harness.case('tagged'), 'tagged-' + mode)
        q.write('automod.conf', conf)
        q.hub(*order)
        header = q.read('mod.h')
        for name in INSTANCES:
            q.check(name in header, f'{mode}: the header should have {name}')
        std = '-std=gnu99' if mode == 'builtin' else '-std=gnu11'
        for f in ['app.c', 'run.c', 'parse.c']:
            q.cc(std, '-Wall', '-Wextra', '-Werror', '-I.', '-c', f, '-o', f[:-2] + '.o')
        q.link('demo', ['app.o', 'run.o', 'parse.o'])
        lines = [l for l in q.output('demo').split('\n') if l]
        expect = [f'{i} {v}' for i, v in enumerate(EXPECT)]
        q.check(lines[:len(EXPECT)] == expect, f'{mode}: the results should be {EXPECT}, got {lines}')
        if mode != 'off':
            q.check(lines[len(EXPECT):] == ['dispatch agrees with explicit: yes'],
                    f'{mode}: the dispatch calls should agree with the explicit ones, got {lines}')
        p.note(f'{mode} in the order {" ".join(order)}: {len(EXPECT)} results, every instance named')
