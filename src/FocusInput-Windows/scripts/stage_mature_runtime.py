"""Stage an isolated native runtime and all non-system DLL imports; no installation."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import struct

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT.parent/'FocusInput-Core/build/mature-engine-baseline'
X86 = '--x86' in sys.argv
DEST = ROOT/('build-mature-adapter/stage-x86' if X86 else 'build-mature-adapter/stage')


def main():
    sources = [BASE/'native-edit-graph', BASE/'native-edit-graph/bin',
               BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']
    if X86:
        sources = [BASE/'native-edit-graph-x86', BASE/'native-edit-graph-x86/bin',
                   BASE/'windows-sdk-x86/bin', BASE/'msys2/mingw32/bin']
    runtime = DEST/'runtime';runtime.mkdir(parents=True, exist_ok=True)
    assets = DEST/'assets';assets.mkdir(exist_ok=True)
    reader = BASE/'msys2/clang64/bin/llvm-readobj.exe'
    env = dict(os.environ);env['PATH'] = str(BASE/'msys2/clang64/bin')+';'+env.get('PATH', '')
    queue = [sources[0]/'libmature_session_bridge.dll'];done = {}
    while queue:
        source = queue.pop(0)
        key = source.name.lower()
        if key in done:
            continue
        if not source.is_file():
            raise FileNotFoundError(source)
        data = source.read_bytes()
        pe = struct.unpack_from('<I', data, 0x3c)[0]
        machine = struct.unpack_from('<H', data, pe + 4)[0]
        if machine != (0x14c if X86 else 0x8664):
            raise RuntimeError('Runtime architecture mismatch: ' + str(source))
        output = subprocess.check_output([str(reader), '--coff-imports', str(source)], env=env, text=True, encoding='utf-8')
        imports = re.findall(r'^\s+Name: ([^\r\n]+\.dll)\s*$', output, re.M | re.I)
        done[key] = dict(source=str(source), imports=imports)
        shutil.copy2(source, runtime/source.name)
        for name in imports:
            dependency = next((folder/name for folder in sources if (folder/name).is_file()), None)
            if dependency:
                queue.append(dependency)
            elif (Path(os.environ['SystemRoot'])/'System32'/name).is_file() or name.lower().startswith(('api-ms-', 'ext-ms-')):
                continue
            else:
                raise FileNotFoundError('unresolved runtime import '+name)
    for name in ['sc.dict', 'zh_CN.lm', 'en_dict.txt']:
        shutil.copy2(BASE/'native-data'/name, assets/name)
    (DEST/'runtime-manifest.json').write_text(json.dumps(done, indent=2), encoding='utf-8')
    print('STAGED_DLLS', len(done), 'NO_INSTALLATION', str(DEST))


if __name__ == '__main__':
    main()
