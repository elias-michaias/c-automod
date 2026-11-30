#!/usr/bin/env python3
"""Write a synthetic automod project for benchmarking.

Module i is `m<i>.c`. Each file imports the module before it, so calls cross
files and the header grows with the project. Every fourth function is marked
`// -- private`, and the chain never calls a private one.

  python3 bench/synth.py /tmp/proj --files 50 --decls 20
"""
import argparse
import os


def write_project(root, files, decls):
    """Write `files` modules into root. Returns (file names, total line count)."""
    os.makedirs(root, exist_ok=True)
    names = []
    total = 0
    for i in range(files):
        m = f'm{i}'
        big = m.upper()
        out = [f'#define module {m}']
        if i > 0:
            out.append(f'#define import (m{i - 1})')
        out += ['#include "mod.h"', '',
                f'typedef unsigned int {m}_u32;',
                f'struct {m}_pt {{ int x; int y; }};', '']
        for k in range(decls):
            callee = k if k % 4 != 3 else k - 1
            out.append(f'#define {big}_K{k} {k}')
            if k % 4 == 3:
                out.append('// -- private')
            if i > 0:
                out.append(f'int {m}_f{k}(int x) {{ return m{i - 1}_f{callee}(x) + {big}_K{k}; }}')
            else:
                out.append(f'int {m}_f{k}(int x) {{ return x + {big}_K{k}; }}')
            out.append(f'{m}_u32 {m}_s{k}({m}_u32 v) {{ return v + {big}_K{k}; }}')
            out.append(f'struct {m}_pt {m}_p{k}(int x) {{ struct {m}_pt p = {{ x, {big}_K{k} }}; return p; }}')
        name = f'{m}.c'
        with open(os.path.join(root, name), 'w') as f:
            f.write('\n'.join(out) + '\n')
        names.append(name)
        total += len(out)
    return names, total


def main():
    ap = argparse.ArgumentParser(description='Write a synthetic automod project.')
    ap.add_argument('dir')
    ap.add_argument('--files', type=int, default=10, help='number of modules')
    ap.add_argument('--decls', type=int, default=20, help='functions per module')
    args = ap.parse_args()
    names, lines = write_project(args.dir, args.files, args.decls)
    print(f'wrote {len(names)} files, {lines} lines, to {args.dir}')


if __name__ == '__main__':
    main()
