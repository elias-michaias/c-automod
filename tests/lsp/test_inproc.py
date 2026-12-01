"""`automod lsp` regenerating in the server's own process, which is how Windows runs it (there is no fork
there). AUTOMOD_LSP_INPROC=1 makes every platform do the same, so the vendored projects are checked on
this path: a build's state must not carry into the next project's header."""
import os

import test_vendor

PROJECT = None


def run(p):
    os.environ['AUTOMOD_LSP_INPROC'] = '1'
    try:
        test_vendor.run(p)
    finally:
        del os.environ['AUTOMOD_LSP_INPROC']
