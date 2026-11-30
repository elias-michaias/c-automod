"""The quick start in README.md, built and run as written: three sections, one program. Cycles:
even and odd import each other. Generics: vec(T) is instantiated for int and double. Composition:
Set is a functor over the Ordered signature, applied to IntOrd. The program prints one line per
section. The readme test checks that every file here is shown in the README, as it is."""


def run(p):
    p.hub('even.c', 'odd.c', 'vec.c', 'ordered.c', 'intord.c', 'set.c', 'sets.c', 'main.c')
    p.cc('-std=c99', '-Wpedantic', '-Wall', '-Wextra', '-o', 'app',
         'main.c', 'even.c', 'odd.c', 'sets.c', 'intord.c')
    p.check(p.output('app') == '1 1\n2 ints, 1 doubles, first 3\n2 distinct',
            'the quick start should print its three lines')
