"""Install x86 TSF without changing the x64 COM registration."""
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess


def main():
    source = Path(__file__).resolve().parents[1] / 'build-core-x86/bin'
    dll = source / 'focus_tsf.dll'
    data = dll.read_bytes()
    offset = struct.unpack_from('<I', data, 60)[0]
    if struct.unpack_from('<H', data, offset + 4)[0] != 0x14c:
        raise RuntimeError('Expected an x86 TSF DLL')
    digest = hashlib.sha256(data).hexdigest()[:16]
    target = Path(os.environ['LOCALAPPDATA']) / 'FocusInput/x86' / digest
    target.mkdir(parents=True, exist_ok=True)
    for name in ('focus_tsf.dll', 'focus-register.exe', 'focus.ico'):
        destination = target / name
        if not destination.exists() or destination.read_bytes() != (source / name).read_bytes():
            shutil.copy2(source / name, destination)
    shutil.copytree(source / 'resources', target / 'resources', dirs_exist_ok=True)
    subprocess.run([str(target / 'focus-register.exe'), 'update-user-com'], check=True)
    subprocess.run([str(target / 'focus-register.exe'), 'probe-com'], check=True)
    print(f'Installed x86 TSF: {target}')


if __name__ == '__main__':
    main()
