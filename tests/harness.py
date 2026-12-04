"""What the tests share: where automod is, a scratch copy of a project, the commands that
build and run it, and the failures a test reports. A test is a module with run(p), where p
is a Project; run.py loads the tests and says which project each one gets."""
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

TESTS = Path(__file__).resolve().parent
REPO = TESTS.parent
EXE = str(REPO / ('automod.exe' if os.name == 'nt' else 'automod'))
CC = os.environ.get('CC', 'cc')
CLANG = os.environ.get('CLANG', 'clang')
SUFFIX = '.exe' if os.name == 'nt' else ''

# The types pass (which types the calls to manual functions, and the own type arguments) runs on every system: a fork
# per round on POSIX, the same command run again on Windows. AUTOMOD_NO_TYPES_PASS=1 turns it off, to check the tests
# that need it.
TYPES_PASS = not os.environ.get('AUTOMOD_NO_TYPES_PASS')

# written by the hub or by a test run; a scratch copy leaves these out
GENERATED = {'mod.h', 'mod.h.symbols', '.automod', '__pycache__'}


# every scratch folder made in this run, so the runner can remove them when a test passes
CREATED = []


class Check(Exception):
    """A check failed: the test stops, and the message says what was wrong."""


class Skip(Exception):
    """The test can't run here, and the message says why."""


def _ignore(_dir, names):
    return [n for n in names if n in GENERATED or n.endswith(('.o', '.pyc'))]


class Project:
    """A scratch copy of a project folder, or an empty folder when src is None. Commands
    run inside it, and it's removed when the test passes."""

    def __init__(self, src=None, name='scratch'):
        self.dir = Path(tempfile.mkdtemp(prefix=f'automod-{name}-'))
        CREATED.append(self.dir)
        if src is not None:
            shutil.copytree(src, self.dir, ignore=_ignore, dirs_exist_ok=True)

    def path(self, *rel):
        return self.dir.joinpath(*rel)

    def write(self, rel, text):
        p = self.path(rel)
        p.parent.mkdir(parents=True, exist_ok=True)
        with open(p, 'w', newline='\n') as f:
            f.write(text)

    def read(self, rel):
        return self.path(rel).read_text()

    def header(self, folder=''):
        """The generated header's declarations, in folder: mod.h, or with views its full copy, which the views are cut from."""
        full = Path(folder, '.automod/views/full.h').as_posix()
        return self.read(full) if self.path(full).exists() else self.read(Path(folder, 'mod.h').as_posix())

    def run(self, argv, ok=True, msg=None, cwd=None):
        """Runs argv in the project, or in cwd within it. ok=True expects success, ok=False a
        failure, and ok=None accepts either. msg must appear in the output. Returns the
        completed process."""
        argv = [str(a) for a in argv]
        folder = self.dir / cwd if cwd else self.dir
        p = subprocess.run(argv, cwd=str(folder), capture_output=True, text=True)
        out = p.stdout + p.stderr
        what = ' '.join(argv[:2])
        if ok and p.returncode != 0:
            raise Check(f'`{what}` failed with {p.returncode}:\n{out}')
        if ok is False and p.returncode == 0:
            raise Check(f'`{what}` should have failed')
        if msg is not None and msg not in out:
            raise Check(f'`{what}` should say {msg!r}, said:\n{out}')
        return p

    def hub(self, *files, **kw):
        return self.run([EXE, 'hub', *files], **kw)

    def cc(self, *args, **kw):
        return self.run([CC, *args], **kw)

    def link(self, out, objs, **kw):
        return self.run([CC, '-o', out + SUFFIX, *objs], **kw)

    def output(self, prog, cwd=None):
        """What the program named prog prints, without the final newline. prog is a path
        within the project (or within cwd), and the program's own suffix is added."""
        folder = self.dir / cwd if cwd else self.dir
        return self.run([folder / (prog + SUFFIX)]).stdout.rstrip('\n')

    def check(self, cond, label):
        if not cond:
            raise Check(label)

    def note(self, text):
        print(f'  {text}')


# c-trait, which the trait cases build with: its repository and the commit they're checked against, so a change
# upstream doesn't change what the tests compile
C_TRAIT_REPO = 'https://github.com/elias-michaias/c-trait'
C_TRAIT_REF = '9daa690c95d75c6b5502e99d058d9f37dca291a5'
C_TRAIT_DIR = TESTS / '.c-trait'


def c_trait_header():
    """c-trait's trait.h: the path in C_TRAIT_H, or the pinned commit, cloned once into tests/.c-trait. None when
    neither is there (no git, or no network)."""
    path = os.environ.get('C_TRAIT_H')
    if path:
        return path
    head = C_TRAIT_DIR / 'trait.h'
    stamp = C_TRAIT_DIR / '.ref'
    if head.is_file() and stamp.is_file() and stamp.read_text().strip() == C_TRAIT_REF:
        return str(head)
    if not shutil.which('git'):
        return None
    tmp = Path(tempfile.mkdtemp(prefix='c-trait-', dir=str(TESTS)))
    try:
        steps = [['git', 'init', '-q'], ['git', 'fetch', '-q', '--depth', '1', C_TRAIT_REPO, C_TRAIT_REF],
                 ['git', 'checkout', '-q', 'FETCH_HEAD']]
        for argv in steps:
            if subprocess.run(argv, cwd=str(tmp), capture_output=True, text=True).returncode:
                return None
        (tmp / '.ref').write_text(C_TRAIT_REF + '\n')
        shutil.rmtree(C_TRAIT_DIR, ignore_errors=True)
        tmp.rename(C_TRAIT_DIR)
        tmp = None
        return str(head)
    finally:
        if tmp is not None:
            shutil.rmtree(tmp, ignore_errors=True)


def c_trait(p):
    """Copies c-trait's trait.h into the project. The trait cases need it: from C_TRAIT_H, or from c-trait's
    repository at the pinned commit, which the suite clones; without either they're skipped."""
    path = c_trait_header()
    if not path:
        raise Skip("needs c-trait's trait.h: set C_TRAIT_H, or let the suite clone c-trait (git and the network)")
    shutil.copy(path, p.path('trait.h'))


def has_line(text, prefix):
    """Whether a line of text starts with prefix: grep '^prefix' in the tests' terms."""
    return any(line.startswith(prefix) for line in text.splitlines())


def case(*parts):
    """A path under tests/cases, for a test that reuses another case's fixtures."""
    return TESTS.joinpath('cases', *parts)
