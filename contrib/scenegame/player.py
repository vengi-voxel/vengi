"""Publish a matched browser loader and WASM binary under one immutable URL."""

import hashlib
import re
import sys
from pathlib import Path


PLAYER = ('vengi-scenegame.js', 'vengi-scenegame.wasm')


def version(directory):
    pair = b''.join(hashlib.sha256((directory / name).read_bytes()).digest() for name in PLAYER)
    return hashlib.sha256(pair).hexdigest()[:20]


def link_player(html, release):
    # Emscripten resolves both the WASM and its worker relative to the script URL.
    pattern = r'(<script\b[^>]*\bsrc=["\']?)(?:\./|/player/[0-9a-f]+/)?vengi-scenegame\.js(?=["\'\s>])'
    result, count = re.subn(pattern, rf'\g<1>/player/{release}/vengi-scenegame.js', html)
    if count != 1:
        raise ValueError('Expected exactly one SceneGame script')
    return result


if __name__ == '__main__':
    source = Path(sys.argv[1])
    release = version(source)
    html = (source / 'index.html').read_text(encoding='utf-8')
    Path(sys.argv[2]).write_text(link_player(html, release), encoding='utf-8')
    print(release)
