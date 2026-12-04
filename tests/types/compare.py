"""Compares the C declaration analyzer (the analyzer in automod.c) with clang's declarations, through canon.py.

For a translation unit, the analyzer reads `clang -E` output and prints a row per declaration; the oracle reads
clang's AST and prints the same rows. A row is (file basename, line, column, kind, name, canonical type).

The rows are compared as multisets, in these steps:
  1. exact: the same row, column included. The analyzer's column is known when its line was lexed to the source's
     own tokens (see assign_columns in automod.c); the oracle's comes from clang.
  2. unknown column: the analyzer couldn't tell the column (a macro touched the line), so the row is matched
     without it.
  3. the rest, which are real differences, except two kinds that are macro spelling, not types: a row that differs
     only in its line (a macro argument spelled on another line), and a row that differs in file and line too (a
     macro's own spelling, which clang reports where the macro is defined). Those are counted, not hidden.
Anything left over is printed with both sides' rows.

    python3 compare.py [clang args...] source.c

COMPARE_KINDS=decls compares the declaration rows alone; by default expression rows are compared too.
"""
import os
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import canon  # noqa: E402

KINDS = {'TypedefDecl', 'FunctionDecl', 'VarDecl', 'ParmVarDecl', 'FieldDecl'}
SKIP_FILES = {None, '<built-in>', '<command line>'}


def analyzer():
    """The hub's own analyzer: automod types FILE prints the rows the comparison reads."""
    exe = HERE.parent.parent / 'automod'
    if not exe.exists():
        subprocess.run(['make', '-C', str(HERE.parent.parent), 'automod'], check=True)
    return exe


def analyzer_rows(args, source):
    pre = subprocess.run(['clang', '-E', *args, source], capture_output=True, text=True, check=False)
    if pre.returncode != 0:
        raise RuntimeError(pre.stderr[:400])
    with tempfile.NamedTemporaryFile('w', suffix='.i', delete=False) as f:
        f.write(pre.stdout)
        name = f.name
    try:
        out = subprocess.run([str(analyzer()), 'types', name], capture_output=True, text=True, check=False)
    finally:
        os.unlink(name)
    if out.returncode != 0:
        raise RuntimeError(out.stderr.strip())
    rows = []
    for line in out.stdout.splitlines():
        base, ln, col, kind, name_, c = line.split('\t', 5)
        if kind in ('StmtExprValue', 'StmtExprRefuse'):
            # the lowering's rows: a statement expression's value, which clang's AST has no row for
            continue
        rows.append((base, int(ln), int(col), kind, name_, c))
    return rows


def is_expression(kind):
    return kind.endswith(('Expr', 'Operator', 'Literal'))


def oracle_rows(args, source):
    root = canon.dump(args, source)
    rows, gaps = canon.declarations(root)
    rows = rows + canon.expression_rows(root, {}, canon.typedef_table(root))
    out = []
    for file, line, col, kind, name_, c in rows:
        if file in SKIP_FILES or not (kind in KINDS or is_expression(kind)):
            continue
        out.append((os.path.basename(file), line, col or 0, kind, name_, c))
    return out, gaps


def match(mine, theirs):
    """Pairs the rows in order of strength; returns the counts and what's left on each side. Each step indexes the
    other side by its key, so a unit with many rows is matched in one pass per step."""
    counts = Counter()
    mine = Counter(mine)
    theirs = Counter(theirs)

    def take(key, label, rows=None):
        # pairs every row of `rows` (all of mine, when None) with the equal-keyed rows on the other side
        index = {}
        for other in theirs:
            index.setdefault(key(other), []).append(other)
        for row in list(mine if rows is None else rows):
            for other in index.get(key(row), []):
                if not mine.get(row):
                    break
                if not theirs.get(other):
                    continue
                n = min(mine[row], theirs[other])
                mine[row] -= n
                theirs[other] -= n
                counts[label] += n
                if not mine[row]:
                    del mine[row]
                if not theirs[other]:
                    del theirs[other]

    take(lambda r: r, 'exact')
    # the analyzer's column unknown: same everything else, column left out
    unknown = [row for row in mine if row[2] == 0]
    take(lambda r: (r[0], r[1], r[3], r[4], r[5]), 'column unknown', rows=unknown)
    # the same line and name, but another column: a real error in the analyzer's columns, not hidden
    take(lambda r: (r[0], r[1], r[3], r[4], r[5]), 'column differs')
    take(lambda r: (r[0], r[3], r[4], r[5]), 'line differs (macro argument)')
    take(lambda r: (r[3], r[4], r[5]), 'location differs (macro spelling)')
    return counts, +mine, +theirs


def main():
    args = sys.argv[1:]
    source = args[-1]
    cc_args = args[:-1]
    mine_rows = analyzer_rows(cc_args, source)
    theirs_rows, gaps = oracle_rows(cc_args, source)
    if os.environ.get('COMPARE_KINDS') == 'decls':
        # declarations only: the phase 1 check, without the expression rows
        mine_rows = [r for r in mine_rows if not is_expression(r[3])]
        theirs_rows = [r for r in theirs_rows if not is_expression(r[3])]
    counts, only_mine, only_theirs = match(mine_rows, theirs_rows)
    agree = counts['exact'] + counts['column unknown']
    print(f'{source}: {agree} rows agree ({counts["exact"]} with their column, {counts["column unknown"]} '
          f'without), {counts["column differs"]} differ only in column, '
          f'{counts["line differs (macro argument)"]} differ only in line and '
          f'{counts["location differs (macro spelling)"]} in location (macro spelling); '
          f'{sum(only_theirs.values())} only in clang, {sum(only_mine.values())} only in the analyzer; '
          f'{len(gaps)} oracle gaps')
    limit = int(os.environ.get('SHOW', '8'))
    for label, bag in (('clang only', only_theirs), ('analyzer only', only_mine)):
        for row, n in list(bag.items())[:limit]:
            print(f'  {label} x{n}: {row}')
    for g in gaps[:limit]:
        print('  oracle gap:', g)
    return 0 if not only_mine and not only_theirs and not gaps else 1


if __name__ == '__main__':
    sys.exit(main())
