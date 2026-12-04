"""The benchmarks at a tiny size, so their scripts and reports keep working. unprefixed.py also checks that the prefixed
and the unprefixed groups have the same symbols and print the same."""
import sys

import harness

PROJECT = None


def run(p):
    bench = harness.REPO / 'bench'
    p.run([sys.executable, bench / 'features.py', '--sizes', '2', '--repeat', '1', '--lsp', '--edits', '2',
           '--label', 'check', '--json', 'bench.json'])
    p.run([sys.executable, bench / 'report.py', 'bench.json'])
    p.run([sys.executable, bench / 'rename.py', '--files', '5,10', '--repeat', '1'])
    p.run([sys.executable, bench / 'unprefixed.py', '--sizes', '3,5', '--decls', '3', '--repeat', '1'])
