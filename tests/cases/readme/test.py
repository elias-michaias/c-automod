"""The README's quick start is the quickstart project: each C code block whose first line names a file
(/* name.c */) is that file, byte for byte, and every .c file of the project is shown. So the README
can't drift from the code it describes."""
import re

import harness

PROJECT = None


def run(p):
    readme = (harness.REPO / 'README.md').read_text()
    shown = {}
    for block in re.findall(r'```c\n(.*?)```', readme, re.S):
        m = re.fullmatch(r'/\* (\S+\.c) \*/', block.split('\n', 1)[0])
        if m:
            shown[m.group(1)] = block
    files = sorted(f.name for f in harness.case('quickstart').glob('*.c'))
    p.check(sorted(shown) == files, f'the README shows {sorted(shown)}, the quickstart has {files}')
    for name in files:
        p.check(shown[name] == harness.case('quickstart', name).read_text(),
                f'the README\'s {name} is not the file in tests/cases/quickstart')
