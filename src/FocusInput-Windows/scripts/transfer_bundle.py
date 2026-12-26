"""Copy the receiver executable and its onedir runtime as one validated bundle."""
from __future__ import annotations

import argparse
import shutil
from pathlib import Path

EXECUTABLE = 'focus-quick-transfer.exe'
RUNTIME = 'transfer-runtime'


def validate_bundle(source: Path) -> None:
    executable = source / EXECUTABLE
    if executable.is_file() and b'MEI\x0c\x0b\x0a\x0b\x0e' not in executable.read_bytes():
        raise ValueError('Receiver executable is missing its embedded PyInstaller archive')
    for path in (source / EXECUTABLE, source / RUNTIME / 'base_library.zip',
                 source / RUNTIME / 'file_page.html'):
        if not path.is_file():
            raise FileNotFoundError(path)
    if not any((source / RUNTIME).glob('python3*.dll')):
        raise FileNotFoundError('Python runtime DLL is missing from the receiver bundle')


def copy_bundle(source: Path, destination: Path) -> None:
    source, destination = source.resolve(), destination.resolve()
    if source == destination or source in destination.parents or destination in source.parents:
        raise ValueError('Receiver source and destination must be separate directories')
    validate_bundle(source)
    destination.mkdir(parents=True, exist_ok=True)
    # Copy the runtime first so an incomplete source cannot replace the executable.
    shutil.copytree(source / RUNTIME, destination / RUNTIME, dirs_exist_ok=True)
    shutil.copy2(source / EXECUTABLE, destination / EXECUTABLE)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('destination', type=Path)
    args = parser.parse_args()
    copy_bundle(args.source, args.destination)
    print('Receiver executable and runtime copied')


if __name__ == '__main__':
    main()
