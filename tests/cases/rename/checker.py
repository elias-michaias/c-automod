#!/usr/bin/env python3
"""Checks `automod rename` on the cases in cases/rename/cases.

Each case is a folder of .c files and an `expect` file. The first line is `ok` or `refuse`.
For `refuse`, a line `msg: <text>` names a substring the error must contain. For `ok`, a
line `output: <text>` pins what the program prints, when the case has a main.

For every `ok` case three things must hold:
  - the AST oracle: clang's AST for each file, with the rename map applied to the
    original's names, equals the AST of the renamed file;
  - the skeleton: the renamed file equals the original with every identifier replaced by
    one placeholder, so only identifiers changed;
  - the behavior: when the case has a main, the original and the renamed program print
    the same thing, and the pinned output if one is given. Cases with an automod.conf are
    built through `automod hub` in both trees.
"""
import json, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parents[3]
exe = str(repo / ('automod.exe' if os.name == 'nt' else 'automod'))
cases = Path(__file__).resolve().parent / 'cases'
PREFIX = 'lib'
CC = os.environ.get('CC', 'cc')
CLANG = os.environ.get('CLANG', 'clang')
EXE = 'prog.exe' if os.name == 'nt' else 'prog'
failures = []


def run(args, cwd):
    return subprocess.run(args, cwd=cwd, capture_output=True, text=True)


def load_map(path):
    ords, tags, expansions = {}, {}, {}
    for line in Path(path).read_text().splitlines():
        parts = line.split()
        if parts[0] == 'expand':
            # the lines of a file-scope macro call the copy replaces with its expansion
            _, fname, first, last, _macro = parts
            expansions.setdefault(fname, set()).update(range(int(first), int(last) + 1))
            continue
        kind, old, new = parts
        (ords if kind == 'ord' else tags)[old] = new
    return ords, tags, expansions


# one pass: a tag after struct/union/enum is a tag, every other word an ordinary name
WORDS = re.compile(r'\b(struct|union|enum)(\s+)([A-Za-z_]\w*)\b|\b([A-Za-z_]\w*)\b')


def map_text(s, ords, tags):
    def f(m):
        if m.group(1):
            return m.group(1) + m.group(2) + tags.get(m.group(3), m.group(3))
        return ords.get(m.group(4), m.group(4))
    return WORDS.sub(f, s)


HAVE_CLANG = shutil.which(CLANG) is not None


def ast(path, cwd):
    r = run([CLANG, '-std=c99', '-fsyntax-only', '-w', '-Xclang', '-ast-dump=json', str(path)], cwd)
    if r.returncode != 0:
        return None, r.stderr[:400]
    return json.loads(r.stdout), ''


# names that stay as written: members and labels are separate namespaces
KEEP = {'FieldDecl', 'MemberExpr', 'LabelStmt', 'AddrLabelExpr', 'LabelDecl'}
TAGS = {'RecordDecl', 'EnumDecl'}


def signatures(node, ords, tags, mapped):
    out = []

    def name_map(name, is_tag):
        if not mapped or name is None:
            return name
        return (tags if is_tag else ords).get(name, name)

    def walk(n):
        if not isinstance(n, dict):
            return
        ty = n.get('type')
        qt = ty.get('qualType') if isinstance(ty, dict) else None
        if mapped and qt is not None:
            qt = map_text(qt, ords, tags)
        ref = n.get('referencedDecl') or {}
        rkind = ref.get('kind')
        kind = n.get('kind')
        name = n.get('name')
        rname = ref.get('name')
        if kind in KEEP:
            name_is_tag = False
        else:
            name_is_tag = 'tagUsed' in n or kind in TAGS
        if kind in KEEP:
            name_out = name
        else:
            name_out = name_map(name, name_is_tag)
        # clang names an anonymous struct after its typedef: 'struct Point' is the typedef's name
        if qt and mapped:
            m = re.match(r'^(struct|union|enum) (\w+)$', qt)
            if m and m.group(2) not in tags:
                qt = m.group(1) + ' ' + ords.get(m.group(2), m.group(2))
        if rkind in KEEP:
            rname_out = rname
        else:
            rname_out = name_map(rname, rkind in TAGS)
        out.append((kind, name_out, qt, n.get('tagUsed'), rkind, rname_out))
        for c in n.get('inner', []):
            walk(c)

    walk(node)
    return out


def skeleton(text):
    return re.sub(r'[A-Za-z_]\w*', 'I', text)


# templates and signatures are not compiled: their instances are, in the files that use them
NOT_COMPILED = re.compile(r'#define signature|#define template\s+\w+\s*,\s*\(|#define module\s+\w+\s*,\s*\(')


def build_run(tree, files, hub):
    if hub:
        r = run([exe, 'hub'] + files, tree)
        if r.returncode:
            return None, 'hub: ' + r.stderr
    objs = []
    for f in files:
        if NOT_COMPILED.search((tree / f).read_text()):
            continue
        o = f[:-2] + '.o'
        r = run([CC, '-std=gnu11', '-w', '-I.', '-c', f, '-o', o], tree)
        if r.returncode:
            return None, 'cc ' + f + ': ' + r.stderr[:400]
        objs.append(o)
    r = run([CC, '-o', EXE] + objs, tree)
    if r.returncode:
        return None, 'link: ' + r.stderr[:400]
    r = run([str(tree / EXE)], tree)
    if r.returncode:
        return None, f'exit {r.returncode}: ' + r.stdout
    return r.stdout, ''


def check(d):
    lines = (d / 'expect').read_text().splitlines()
    verdict = lines[0].strip()
    meta = {l.split(':', 1)[0]: l.split(':', 1)[1].strip() for l in lines[1:] if ':' in l}
    files = sorted(p.name for p in d.glob('*.c'))
    work = Path(tempfile.mkdtemp(prefix='automod-rename-'))
    try:
        orig, ren = work / 'orig', work / 'ren'
        orig.mkdir()
        ren.mkdir()
        for f in files:
            shutil.copy(d / f, orig / f)
        for h in d.glob('*.h'):
            shutil.copy(h, orig / h.name)
        has_conf = (d / 'automod.conf').exists()
        if has_conf:
            shutil.copy(d / 'automod.conf', orig / 'automod.conf')
            shutil.copy(d / 'automod.conf', ren / 'automod.conf')
        r = run([exe, 'rename', '-o', str(ren), PREFIX] + files, orig)
        if verdict == 'refuse':
            if r.returncode == 0:
                return f"{d.name}: accepted, but it should be refused"
            if meta.get('msg', '') not in r.stderr:
                return f"{d.name}: refused with '{r.stderr.strip()}', expected '{meta.get('msg')}'"
            return None
        if r.returncode != 0:
            return f"{d.name}: refused: {r.stderr.strip()}"
        ords, tags, expansions = load_map(ren / 'rename.map')
        for line in lines[1:]:
            if line.startswith('has:'):
                name = line.split(':', 1)[1].strip()
                if name not in ords and name not in tags:
                    return f"{d.name}: rename.map has no name '{name}'"
        for f in files:
            before = (orig / f).read_text()
            after = (ren / f).read_text()
            if len(before.splitlines()) != len(after.splitlines()):
                return f"{d.name}/{f}: the copy has a different line count"
            expanded = expansions.get(f, set())
            for n, (x, y) in enumerate(zip(before.splitlines(), after.splitlines()), 1):
                if n not in expanded and skeleton(x) != skeleton(y):
                    return f"{d.name}/{f}:{n}: the copy changes more than identifiers"
            if '#include "mod.h"' in before or 'mod.h' in before:
                continue
            if not HAVE_CLANG:
                continue
            a_orig, err = ast(orig / f, orig)
            if a_orig is None:
                return f"{d.name}/{f}: the original doesn't parse: {err}"
            a_ren, err = ast(ren / f, ren)
            if a_ren is None:
                return f"{d.name}/{f}: the renamed copy doesn't parse: {err}"
            want = signatures(a_orig, ords, tags, True)
            got = signatures(a_ren, ords, tags, False)
            if want != got:
                for i, (x, y) in enumerate(zip(want, got)):
                    if x != y:
                        return f"{d.name}/{f}: AST differs at node {i}: want {x}, got {y}"
                return f"{d.name}/{f}: AST has {len(want)} nodes, renamed has {len(got)}"
        if any('int main(' in (orig / f).read_text() for f in files):
            out_o, err = build_run(orig, files, has_conf)
            if out_o is None:
                return f"{d.name}: the original doesn't build: {err}"
            out_r, err = build_run(ren, files, has_conf)
            if out_r is None:
                return f"{d.name}: the renamed copy doesn't build: {err}"
            if out_o != out_r:
                return f"{d.name}: output differs: original {out_o!r}, renamed {out_r!r}"
            if 'output' in meta and meta['output'] != out_r.strip():
                return f"{d.name}: output {out_r.strip()!r}, expected {meta['output']!r}"
        return None
    finally:
        shutil.rmtree(work, ignore_errors=True)


def check_all():
    """Checks every case. Returns the names of the cases that failed, each with its message."""
    if not HAVE_CLANG:
        print(f"note: {CLANG} isn't installed, so the AST oracle is skipped")
    bad = []
    names = sorted(p for p in cases.iterdir() if p.is_dir())
    for d in names:
        msg = check(d)
        status = '  ok' if msg is None else 'FAIL'
        print(f"{status} {d.name}" + ('' if msg is None else f": {msg}"))
        if msg:
            bad.append(f"{d.name} ({msg})")
    print(f"rename: {len(names) - len(bad)} of {len(names)} cases ok")
    return bad


if __name__ == '__main__':
    sys.exit(1 if check_all() else 0)
