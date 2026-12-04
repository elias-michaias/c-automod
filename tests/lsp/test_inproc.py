"""`automod lsp` regenerating in the server's own process, which is how Windows runs it (there is no fork
there). AUTOMOD_LSP_INPROC=1 makes every platform do the same, so the vendored projects are checked on
this path: a build's state must not carry into the next project's header. The features then run with
AUTOMOD_TYPES_SPAWN=1 too, as Windows runs a dispatch project's types pass in the server."""
import os

import test_features
import test_vendor

PROJECT = None


def run(p):
    os.environ['AUTOMOD_LSP_INPROC'] = '1'
    try:
        test_vendor.run(p)
        # and as Windows runs the types pass of a dispatch project: each round a started program (automod lsp-round)
        # that reads the server's project and buffers from a state file
        os.environ['AUTOMOD_TYPES_SPAWN'] = '1'
        test_features.run(p)
    finally:
        del os.environ['AUTOMOD_LSP_INPROC']
        os.environ.pop('AUTOMOD_TYPES_SPAWN', None)
