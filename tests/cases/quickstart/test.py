"""The quick start in README.md, built and run as written: three sections, one program. Cycles:
even and odd import each other, and odd calls a function defined below it in the same file.
Generics: the generic type vec(T) is instantiated for int and double, and the generic function max_of(T) for int. Composition: Set is a functor over the Ordered
signature, applied to IntOrd. The program prints one line per section. The order doesn't matter: the
hub takes the files in any order, and an import list in any order, so the test builds the program both
ways and checks that the output is the same. The readme test checks that every file here is shown in
the README, as it is."""
import re

import harness

PROJECT = None
FILES = ['even.c', 'odd.c', 'vec.c', 'num.c', 'ordered.c', 'intord.c', 'set.c', 'sets.c', 'main.c']
EXPECTED = '1 1 7\n2 ints, 1 doubles, largest 4\n2 distinct'


def build(p, files):
    p.hub(*files)
    p.cc('-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-o', 'app',
         'main.c', 'even.c', 'odd.c', 'sets.c', 'intord.c')
    return p.output('app')


def run(p):
    for f in FILES:
        p.write(f, harness.case('quickstart', f).read_text())
    p.write('automod.conf', harness.case('quickstart', 'automod.conf').read_text())
    p.check(build(p, FILES) == EXPECTED, 'the quick start should print its three lines')

    p.check(build(p, list(reversed(FILES))) == EXPECTED, 'the hub should take the files in any order')

    q = harness.Project(harness.case('quickstart'), 'quickstart-imports')
    text = q.read('main.c')
    names = re.search(r'#define import \((.*?)\)', text).group(1).split(', ')
    q.write('main.c', text.replace(f'#define import ({", ".join(names)})',
                                   f'#define import ({", ".join(reversed(names))})'))
    p.check(build(q, FILES) == EXPECTED, 'an import list in any order should print the same')
