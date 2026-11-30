"""Pruning on a run: a stale instance source goes, and so do stale module files (signatures and
fragments). A file that isn't generated stays, and so does one generated for another header."""
PROJECT = 'tests/cases/dispatch'


def run(p):
    p.write('automod.conf', 'out=mod.h\nfragments=on\n')
    p.hub('vec.c', 'app.c', 'run.c')
    p.write('.automod/gen/vec_gone.c', '/* automod: instance for mod.h, generated: do not edit */\n')
    p.write('.automod/gen/other_gone.c', '/* automod: instance for other.h, generated: do not edit */\n')
    p.write('mine.c', '/* my own file */\n')
    p.write('.automod/mods/gone.pub.sig', 'stale\n')
    p.write('.automod/mods/gone.h', '/* automod: fragment of mod.h, generated: do not edit */\n')
    p.write('.automod/mods/other_gone.h', '/* automod: fragment of other.h, generated: do not edit */\n')
    p.write('.automod/mods/mine.h', '/* my own file */\n')
    p.hub('vec.c', 'app.c', 'run.c')
    p.check(not p.path('.automod/gen/vec_gone.c').exists(), 'a stale instance source should go')
    p.check(not p.path('.automod/mods/gone.pub.sig').exists(), 'a stale signature should go')
    p.check(not p.path('.automod/mods/gone.h').exists(), 'a stale fragment should go')
    p.check(p.path('.automod/mods/other_gone.h').exists(), 'a fragment of another header should stay')
    p.check(p.path('.automod/mods/mine.h').exists(), 'a file of the user\'s should stay')
    p.check(p.path('.automod/mods/vec_int.h').exists(), 'the live fragments should stay')
    p.check(p.path('.automod/gen/other_gone.c').exists(), 'an instance source of another header should stay')
    p.check(p.path('mine.c').exists(), 'a file of the user\'s should stay')
    p.check(not p.path('vec_int.c').exists(), 'instances are not written as sources in inline mode')
