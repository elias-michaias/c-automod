"""monomorphize= in automod.conf: on by default, the build writes the monomorphized copies in .automod/mono, whatever
dispatch is (dispatch=off has no dispatch symbol in the header, and the copies still name each instance). off skips
them. dispatch takes off, c11 or builtin: mono is not a dispatch mode, and a bad monomorphize value stops the build."""
import harness

PROJECT = None
MODULES = ['tpl.c', 'app.c', 'run.c']


def run(p):
    if not harness.POSIX:
        raise harness.Skip("the monomorphized build runs on POSIX systems only")
    for f in MODULES:
        p.write(f, harness.case('stmt_expr_tplop', f).read_text())
    p.write('automod.conf', 'out=mod.h\n')
    p.hub(*MODULES)
    p.check(p.path('.automod', 'mono', 'app.c').exists(), 'the default should write the monomorphized copies')
    p.check('#define box_mix_(' not in p.read('.automod/views/full.h'),
            'dispatch=off, the default, should write no dispatch symbol')
    p.write('automod.conf', 'out=mod.h\ndispatch=c11\nmonomorphize=off\n')
    p.run(['rm', '-rf', str(p.path('.automod'))])
    p.hub(*MODULES)
    p.check(not p.path('.automod', 'mono').exists(), 'monomorphize=off should write no monomorphized copies')
    p.write('automod.conf', 'out=mod.h\ndispatch=mono\n')
    p.hub(*MODULES, ok=False, msg='bad dispatch value')
    p.write('automod.conf', 'out=mod.h\nmonomorphize=maybe\n')
    p.hub(*MODULES, ok=False, msg='monomorphize takes on or off')
