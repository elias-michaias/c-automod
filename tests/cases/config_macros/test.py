"""config_macros: every automod.conf setting is a macro in the header, so code can test it with #if.
A setting the file doesn't give has its default: unity off, build make, cc cc. A set one has its value:
dispatch=builtin and typedefs=c11 are 1, the others of their keys are 0. The program's own #if sees them."""
import harness

FLAGS = ['-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I.']


def run(p):
    p.hub('app.c')
    header = p.read('mod.h')
    for line in ['#define AUTOMOD_CONFIG_DISPATCH_BUILTIN 1', '#define AUTOMOD_CONFIG_DISPATCH_OFF 0',
                 '#define AUTOMOD_CONFIG_TYPEDEFS_C11 1', '#define AUTOMOD_CONFIG_UNITY_OFF 1',
                 '#define AUTOMOD_CONFIG_UNITY_GROUP 16', '#define AUTOMOD_CONFIG_BUILD_MAKE 1',
                 '#define AUTOMOD_CONFIG_CC "cc"', '#define AUTOMOD_CONFIG_OUT "mod.h"']:
        p.check(harness.has_line(header, line), f'the header should define: {line}')
    p.cc(*FLAGS, '-c', 'app.c', '-o', 'app.o')
    p.check(p.read('mod.h').count('AUTOMOD_CONFIG_') > 20, 'every setting should be a macro')
