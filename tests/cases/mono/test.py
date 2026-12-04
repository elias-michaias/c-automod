"""The monomorphized build (dispatch=builtin). A project with one template and three typed callers builds three
ways: the builtin build, and the monomorphized one under each configuration that touches it (unity, fragments,
templates=source, and their combinations). Each build is compiled with ninja and linked, and its program must print
what the builtin build prints. The monomorphized build's machine code must call the same functions as the builtin
build's, and its files must have no GNU builtin, _Generic, or __typeof__, and compile as strict C99. A call no
instance takes is refused, with its line."""
import re
import shutil
import subprocess

import harness

PROJECT = None
CONFIGS = [
    ('', 'mono'),
    ('unity=on', 'mono unity'),
    ('fragments=on', 'mono fragments'),
    ('templates=source', 'mono templates=source'),
    ('unity=on\nfragments=on', 'mono unity+fragments'),
    ('templates=source\nunity=on', 'mono templates=source+unity'),
]
OPS = 5
FILES = ('vec.c', 'use0.c', 'use1.c', 'use2.c', 'app.c')


def fixtures(q):
    # vec_op1 calls vec_op0 in the template's body: a call inside an instance, resolved per instance
    q.write('types.h', '#ifndef TYPES_H\n#define TYPES_H\ntypedef int ty0;\ntypedef double ty1;\ntypedef char ty2;\n#endif\n')
    q.write('vec.c', '#define module vec\n#include "mod.h"\n#include "types.h"\n'
            'struct vec(t) { t items[8]; int len; };\n' +
            ''.join(f'int vec_op{i}(t)(struct vec(t) *v, t x) {{ {body} }}\n'
                    for i, body in enumerate(
                        'return vec_op0_(v, x) + 1;' if i == 1 else f'return (int)x + {i} + v->len;'
                        for i in range(OPS))))
    for k in range(3):
        body = ''.join(f'int use{k}_{i}(void) {{ vec(ty{k}) a = {{{{0}}, 0}}; return vec_op{i}_(&a, (ty{k})1); }}\n'
                       for i in range(OPS))
        q.write(f'use{k}.c', f'#define module use{k}\n#define import (vec)\n#include "mod.h"\n'
                '#include "types.h"\n' + body)
    decls = ''.join(f'int use{k}_{i}(void);\n' for k in range(3) for i in range(OPS))
    calls = ''.join(f'  printf("%d\\n", use{k}_{i}());\n' for k in range(3) for i in range(OPS))
    q.write('app.c', '#define module app\n#include "mod.h"\n#include <stdio.h>\n' + decls +
            'int main(void) {\n' + calls + '  return 0;\n}\n')


def ninja_build(q, cwd, cflags):
    q.run(['ninja', '-f', f'{cwd}/automod.ninja' if cwd else 'automod.ninja'], cwd=None)


def build_and_run(q, conf_extra, flags, build_dir, files=FILES, prog='app'):
    """Hub, ninja, link; returns the program's output and the object files' call edges."""
    q.write('automod.conf', f'out=mod.h\nbuild=ninja\ncflags={flags}\n' + conf_extra)
    q.hub(*files)
    ninja = q.path(build_dir, 'automod.ninja')
    q.check(ninja.is_file(), f'{build_dir}/automod.ninja should be written')
    q.run(['ninja', '-f', str(ninja)])
    text = ninja.read_text()
    objs = sorted(set(re.findall(r'^build (\S+\.o):', text, re.M)))
    q.check(objs, f'{build_dir} has no objects')
    q.run(['cc', '-o', prog, *objs], cwd=None)
    out = q.output(prog)
    edges = set()
    for o in objs:
        dis = subprocess.run(['objdump', '-dr', o], cwd=str(q.dir), capture_output=True, text=True).stdout
        fn = None
        pending = False
        for line in dis.splitlines():
            m = re.match(r'^[0-9a-f]+ <(.*)>:$', line)
            if m:
                fn = m.group(1)
                pending = False
            elif fn and 'call' in line:
                t = re.search(r'<([^>]*)>', line)
                # a call whose target is still a relocation shows its own function and an offset: the relocation
                # line below names the target, so only a target without an offset is a call to a named function
                if t and '+0x' not in t.group(1):
                    edges.add((fn, t.group(1)))
                    pending = False
                else:
                    pending = True
            elif fn and pending and ('R_X86_64_PLT32' in line or 'IMAGE_REL_AMD64_REL32' in line):
                # the call's relocation: ELF's PLT32, or COFF's REL32 (Windows), which names the target
                edges.add((fn, line.split()[-1].split('-0x')[0]))
                pending = False
    return out, edges, objs


def run(p):
    if not shutil.which('ninja'):
        raise harness.Skip("the builds are compiled with ninja, which isn't installed")
    ref_q = harness.Project(None, 'mono-ref')
    fixtures(ref_q)
    ref_q.write('automod.conf', '')
    ref_out, ref_edges, _ = build_and_run(ref_q, 'dispatch=builtin\n', '-I. -std=gnu11 -w -O0', '.automod')
    ref_q.check(len(ref_out.splitlines()) == 3 * OPS, 'the builtin program should print one line per call')
    p.note(f'builtin: {len(ref_out.splitlines())} results')
    for conf, label in CONFIGS:
        q = harness.Project(None, 'mono-' + re.sub(r'\W+', '_', conf or 'plain'))
        fixtures(q)
        extra = 'dispatch=builtin\n' + conf + ('\n' if conf else '')
        out, edges, objs = build_and_run(q, extra, '-std=c99 -pedantic-errors -w -O0', '.automod/mono')
        q.check(out == ref_out, f'{label}: the program should print what the builtin build prints')
        q.check(not any(o.startswith('.automod/mono') is False for o in objs), f'{label}: objects should be in .automod/mono')
        for f in q.path('.automod', 'mono').rglob('*'):
            if f.is_file() and f.suffix in ('.c', '.h', '.ninja', '.mk'):
                text = f.read_text(errors='replace')
                for bad in ('__builtin', '_Generic', '__typeof__'):
                    q.check(bad not in text, f'{label}: {f.name} still has {bad}')
        q.check(edges == ref_edges,
                f'{label}: the call targets should match the builtin build\n'
                f'only builtin: {sorted(ref_edges - edges)[:3]}\nonly mono: {sorted(edges - ref_edges)[:3]}')
        p.note(f'{label}: same output and call targets as the builtin build')
    # an operation whose type arguments come from the call's function argument: the explicit tuples
    q = harness.Project(harness.case('dispatch_infer'), 'mono-infer')
    out, edges, objs = build_and_run(q, 'dispatch=builtin\n', '-std=c99 -pedantic-errors -w -O0', '.automod/mono',
                                     files=('option.c', 'app.c', 'run.c'), prog='demo')
    q.check(out == '17', f'the monomorphized dispatch_infer should print 17, printed {out!r}')
    p.note('the explicit-tuple operation (option_map_, own type argument from a function argument) prints 17')
    # a call no instance takes is refused, with its line
    q = harness.Project(None, 'mono-refused')
    fixtures(q)
    q.write('automod.conf', 'out=mod.h\ndispatch=builtin\n')
    q.write('bad.c', '#define module bad\n#define import (vec)\n#include "mod.h"\n'
            'int bad_f(void) { vec(ty0) a = {{0}, 0}; double d = 1.0; return vec_op0_(&d, 1); }\n')
    q.hub('vec.c', 'use0.c', 'bad.c', ok=False, msg='no instance of vec_op0_ takes these argument types')
    p.note('a call no instance takes is refused, with its file and line')
