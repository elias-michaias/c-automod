"""automod rename on the cases in cases/rename/cases: each case is a folder of .c files and an
expect file, and every case that's meant to rename must pass the AST oracle (clang's AST, with the
rename map applied, equals the renamed file's), the skeleton check (only identifiers changed), and
the behavior check (the original and the renamed program print the same thing). The cases that are
meant to be refused must be refused, with the message their expect file names."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import checker  # noqa: E402
import harness  # noqa: E402

PROJECT = None


def run(p):
    bad = checker.check_all()
    if bad:
        raise harness.Check(f'{len(bad)} rename case(s) failed: ' + '; '.join(bad))
