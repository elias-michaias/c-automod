"""File URIs for the LSP tests. An editor encodes the colon of a Windows drive as %3A
(file:///D%3A/...), and Path.as_uri() doesn't, so the tests compare paths, not strings."""
import os
from pathlib import Path
from urllib.parse import unquote, urlparse


def to_uri(path):
    return Path(path).as_uri()


def from_uri(uri):
    path = unquote(urlparse(uri).path)
    if os.name == 'nt' and len(path) > 2 and path[0] == '/' and path[2] == ':':
        path = path[1:]
    return os.path.normpath(path)


def same_file(a, b):
    return os.path.normcase(from_uri(a)) == os.path.normcase(from_uri(b))
