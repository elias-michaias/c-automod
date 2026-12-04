"""automod rename on the cases in cases/rename/cases: each case is a folder of .c files and an
expect file, and every case that's meant to rename must pass the AST oracle (clang's AST, with the
rename map applied, equals the renamed file's), the skeleton check (only identifiers changed), and
the behavior check (the original and the renamed program print the same thing). The cases that are
meant to be refused must be refused, with the message their expect file names."""
import os
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import checker  # noqa: E402
import harness  # noqa: E402

PROJECT = None


def directory_mode():
    """A folder is renamed whole: its files keep their relative paths, a quoted include
    still finds its copy, and the files compile and run against each other."""
    work = Path(tempfile.mkdtemp(prefix='automod-rename-dir-'))
    try:
        src = work / 'src'
        (src / 'sub').mkdir(parents=True)
        (src / 'app.c').write_text('#include <stdio.h>\n#include "sub/b.h"\n'
                                   'int main(void) { printf("%d\\n", ext_b()); return 0; }\n')
        (src / 'sub' / 'b.h').write_text('int ext_b(void);\n')
        (src / 'sub' / 'b.c').write_text('#include "b.h"\nint ext_b(void) { return 3; }\n')
        r = checker.run([checker.exe, 'rename', '-o', str(work / 'out'), 'tp', 'src'], work)
        if r.returncode:
            raise harness.Check('directory rename: ' + r.stderr.strip())
        out = work / 'out'
        for rel in ('app.c', 'sub/b.c', 'sub/b.h', 'rename.map'):
            if not (out / rel).exists():
                raise harness.Check(f'directory rename: {rel} is missing')
        if 'ord ext_b tp_ext_b' not in (out / 'rename.map').read_text():
            raise harness.Check('directory rename: ext_b is not in the map')
        if 'tp_ext_b()' not in (out / 'app.c').read_text():
            raise harness.Check('directory rename: the call was not renamed')
        r = checker.run([checker.CC, '-std=gnu11', '-w', '-I.', '-Isub', 'app.c', 'sub/b.c',
                         '-o', checker.EXE], out)
        if r.returncode:
            raise harness.Check('directory rename: the copy does not build: ' + r.stderr.strip())
        r = checker.run([str(out / checker.EXE)], out)
        if r.returncode or r.stdout.strip() != '3':
            raise harness.Check(f'directory rename: output {r.stdout.strip()!r}, expected 3')
    finally:
        shutil.rmtree(work, ignore_errors=True)


def keep_options():
    """--keep NAME leaves a name as written everywhere, and --keep-file copies a file as
    written. Here sys.h tests the macro WANT, which lib.h defines: without --keep=WANT the
    package renames it and sys.h's test no longer sees it."""
    work = Path(tempfile.mkdtemp(prefix='automod-rename-keep-'))
    try:
        src = work / 'src'
        src.mkdir()
        (src / 'lib.h').write_text('#define WANT 1\nint get_value(void);\nint other(void);\n')
        (src / 'lib.c').write_text('#include "lib.h"\nint get_value(void) { return 7; }\n'
                                   'int other(void) { return 1; }\n')
        (src / 'sys.h').write_text('#ifdef WANT\n#define SYS_WANT 1\n#else\n#define SYS_WANT 0\n#endif\n')
        (src / 'app.c').write_text('#include "lib.h"\n#include "sys.h"\n'
                                   'int main(void) { return get_value() - 7 + other() - 1 + SYS_WANT - 1; }\n')
        kept = ['--keep=WANT', '--keep=get_value', '--keep-file=sys.h']
        r = checker.run([checker.exe, 'rename', *kept, '-o', str(work / 'out'), 'tp', 'src'], work)
        if r.returncode:
            raise harness.Check('keep options: ' + r.stderr.strip())
        out = work / 'out'
        for name in ('WANT', 'get_value'):
            if f'ord {name} ' in (out / 'rename.map').read_text():
                raise harness.Check(f'keep options: {name} was renamed')
        if 'ord other tp_other' not in (out / 'rename.map').read_text():
            raise harness.Check('keep options: other is not in the map')
        if (out / 'sys.h').read_text() != (src / 'sys.h').read_text():
            raise harness.Check('keep options: sys.h was not copied as written')
        r = checker.run([checker.CC, '-std=gnu11', '-w', '-I.', 'app.c', 'lib.c', '-o', checker.EXE], out)
        if r.returncode:
            raise harness.Check('keep options: the copy does not build: ' + r.stderr.strip())
        r = checker.run([str(out / checker.EXE)], out)
        if r.returncode:
            raise harness.Check(f'keep options: the copy returns {r.returncode}, expected 0')
        plain = work / 'plain'
        r = checker.run([checker.exe, 'rename', '-o', str(plain), 'tp', 'src'], work)
        if r.returncode or 'ord WANT tp_WANT' not in (plain / 'rename.map').read_text():
            raise harness.Check('keep options: without --keep, WANT should be renamed')
    finally:
        shutil.rmtree(work, ignore_errors=True)


def system_names():
    """--cpp=cc keeps a name that a system header declares, when the package's code uses it
    and the package declares it only in another unit. compat.h declares the name (uid_t, or ino_t
    where <sys/types.h> has no uid_t, as on Windows), which <sys/types.h> declares too, and user.c
    uses the system's without compat.h. Without the check, the rename gives user.c a name it
    doesn't declare."""
    work = Path(tempfile.mkdtemp(prefix='automod-rename-sys-'))
    try:
        name = None
        for cand in ('uid_t', 'ino_t'):
            (work / 'probe.c').write_text(f'#include <sys/types.h>\n{cand} probe_value;\n')
            r = checker.run([checker.CC, '-std=gnu11', '-fsyntax-only', 'probe.c'], work)
            if not r.returncode:
                name = cand
                break
        if not name:
            raise harness.Skip('system names: this host\'s <sys/types.h> declares neither uid_t nor ino_t')
        src = work / 'src'
        src.mkdir()
        (src / 'compat.h').write_text(f'typedef unsigned int {name};\nint impl_uid({name} u);\n')
        (src / 'impl.c').write_text(f'#include "compat.h"\nint impl_uid({name} u) {{ return (int)u + 1; }}\n')
        (src / 'user.c').write_text('#include <stdio.h>\n#include <sys/types.h>\n'
                                    'int impl_uid(unsigned int u);\n'
                                    f'int main(void) {{ {name} u = 41; printf("%d\\n", impl_uid((unsigned)u)); return 0; }}\n')
        plain = work / 'plain'
        r = checker.run([checker.exe, 'rename', '-o', str(plain), 'tp', 'src'], work)
        if r.returncode:
            raise harness.Check('system names: ' + r.stderr.strip())
        r = checker.run([checker.CC, '-std=gnu11', '-w', 'user.c', 'impl.c', '-o', checker.EXE], plain)
        if r.returncode == 0:
            raise harness.Check('system names: without --cpp=cc the copy should not build')
        out = work / 'out'
        r = checker.run([checker.exe, 'rename', '--cpp=cc', '--cpp-flags=-Isrc', '-o', str(out), 'tp', 'src'], work)
        if r.returncode:
            raise harness.Check('system names: ' + r.stderr.strip())
        if name not in r.stderr:
            raise harness.Check(f'system names: the note does not name {name}')
        if f'ord {name} ' in (out / 'rename.map').read_text():
            raise harness.Check(f'system names: {name} was renamed')
        r = checker.run([checker.CC, '-std=gnu11', '-w', 'user.c', 'impl.c', '-o', checker.EXE], out)
        if r.returncode:
            raise harness.Check('system names: the copy does not build: ' + r.stderr.strip())
        r = checker.run([str(out / checker.EXE)], out)
        if r.returncode or r.stdout.strip() != '42':
            raise harness.Check(f'system names: output {r.stdout.strip()!r}, expected 42')
    finally:
        shutil.rmtree(work, ignore_errors=True)


def unbuilt_definitions():
    """A name the system declares keeps its name when the package defines it only in a file no
    configuration builds: here shim.c stops preprocessing, so its strnlen is not the one app.c
    gets from <string.h>."""
    work = Path(tempfile.mkdtemp(prefix='automod-rename-unbuilt-'))
    try:
        src = work / 'src'
        src.mkdir()
        (src / 'shim.c').write_text('#error no shim on this host\n'
                                    'unsigned long strnlen(const char *s, unsigned long n) { return n; }\n')
        (src / 'app.c').write_text('#include <string.h>\n'
                                   'int main(void) { return (int)strnlen("abcd", 10) - 4; }\n')
        out = work / 'out'
        r = checker.run([checker.exe, 'rename', '--cpp=cc', '--cpp-flags=-Isrc', '-o', str(out), 'tp', 'src'], work)
        if r.returncode:
            raise harness.Check('unbuilt definitions: ' + r.stderr.strip())
        if 'ord strnlen ' in (out / 'rename.map').read_text():
            raise harness.Check('unbuilt definitions: strnlen was renamed')
        r = checker.run([checker.CC, '-std=gnu11', '-w', 'app.c', '-o', checker.EXE], out)
        if r.returncode:
            raise harness.Check('unbuilt definitions: the copy does not build: ' + r.stderr.strip())
    finally:
        shutil.rmtree(work, ignore_errors=True)


def run(p):
    directory_mode()
    keep_options()
    system_names()
    unbuilt_definitions()
    bad = checker.check_all()
    if bad:
        raise harness.Check(f'{len(bad)} rename case(s) failed: ' + '; '.join(bad))
