"""clang reads a template file on its own, as an editor does: a template declared by its head, struct vec(T),
or a functor written #define module Set, (O: Ordered): SetS must parse in the header, and its
dispatch forwarding macros must not replace the template's own definitions. The template's
placeholder types go in a // -- private region, as vec's T does."""
import shutil

import harness

FILES = ['vec.c', 'set.c', 'app.c', 'intord.c']


def run(p):
    if shutil.which(harness.CLANG) is None:
        raise harness.Skip('clang is not installed')
    for mode in ['off', 'builtin']:
        p.write('automod.conf', f'out=mod.h\ndispatch={'builtin' if mode == 'mono' else mode}\n')
        p.hub('ordered.c', 'setS.c', 'intord.c', 'vec.c', 'set.c', 'app.c')
        for f in FILES:
            p.run([harness.CLANG, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-fsyntax-only', '-I.', f])
        p.note(f'clang: {mode} ok')
