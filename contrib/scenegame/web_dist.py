"""Stage a static site for Nginx gzip_static without changing local builds."""

import shutil
import subprocess
import sys
from pathlib import Path


def stage(source, output):
    source, output = source.resolve(), output.resolve()
    if not source.is_dir() or output == source or source in output.parents or output in source.parents:
        raise ValueError('Choose separate build and deployment directories')
    for path in source.rglob('*'):
        if not path.is_file() or path.is_symlink():
            continue
        target = output / path.relative_to(source)
        target.parent.mkdir(parents=True, exist_ok=True)
        asset = path.parent.name == 'scene-assets' and path.suffix in ('.ttf', '.po')
        if asset or path.suffix in ('.js', '.wasm', '.vengi'):
            target = target.with_name(target.name + '.gz')
            with target.open('wb') as stream:
                subprocess.run(['gzip', '-9nc', '--', path], stdout=stream, check=True)
        else:
            shutil.copyfile(path, target)


if __name__ == '__main__':
    stage(Path(sys.argv[1]), Path(sys.argv[2]))
