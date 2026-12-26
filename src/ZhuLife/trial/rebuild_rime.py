"""Build isolated Windows and Android dictionaries. Never deploy to live users."""
import ctypes as c
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import yaml
from rime_baseline import ART, MIG, SOURCE, LOCK, PHONE, compare, sources, snapshot, digest



class Traits(c.Structure):
    _fields_ = [('size', c.c_int)] + [(n, c.c_char_p) for n in
        'shared user name code version app modules'.split()] + [
        ('level', c.c_int), ('log', c.c_char_p), ('prebuilt', c.c_char_p),
        ('staging', c.c_char_p)]


def compile_schema(platform):
    # One native library per process. All writable paths are relative to the job.
    shared = Path('shared').resolve()
    user = Path('user').resolve()
    user.mkdir()
    phone = platform == 'android'
    scheme = 't9' if phone else 'rime_ice'
    dll = (MIG / 'build-librime-t9/bin/Release/rime.dll' if phone else
           Path('C:/Program Files/XiaozhuIME/rime.dll'))
    if not phone:
        shutil.copyfile(Path(os.environ['APPDATA']) / 'Rime/rime_ice.custom.yaml',
                        user / 'rime_ice.custom.yaml')
    (user / 'default.custom.yaml').write_text(
        f'patch:\n  schema_list:\n    - schema: {scheme}\n', 'utf8')
    ref = PHONE if phone else Path(os.environ['APPDATA']) / 'Rime/build'
    # librime embeds source timestamps in the schema covered by the prism checksum.
    for name in (scheme, 'melt_eng'):
        data = yaml.safe_load((ref / (name + '.schema.yaml')).read_text('utf8'))
        for stem, stamp in data['__build_info']['timestamps'].items():
            if stamp and stem in ('default', 'default.custom', 'rime_ice.custom',
                                  'rime_ice.schema', 'symbols_v', 't9.schema', 'melt_eng.schema'):
                path = (user if stem.endswith('.custom') else shared) / (stem + '.yaml')
                # Stay away from whole-second rounding in filesystem clock conversion.
                os.utime(path, (stamp + 0.5, stamp + 0.5))
    lib = c.CDLL(str(dll))
    traits = Traits(c.sizeof(Traits)-4, bytes(shared), bytes(user),
                    app=b'rime.rebuild', level=2, log=bytes(user))
    lib.RimeSetup(c.byref(traits))
    lib.RimeDeployerInitialize(c.byref(traits))
    if not lib.RimeDeployConfigFile(b'default.yaml', b'config_version'):
        raise RuntimeError('default.yaml')
    for name in ('melt_eng', scheme):
        if not lib.RimeDeploySchema(bytes(shared / (name + '.schema.yaml'))):
            raise RuntimeError(name)
    lib.RimeFinalize()


def rebuild():
    lock = json.loads(LOCK.read_text('utf8'))
    compare('sources', lock['sources'], sources(SOURCE))
    out = Path(tempfile.mkdtemp(prefix='rime-rebuild-', dir=ART))
    print(out, flush=True)
    differences = []
    for platform, scheme in [('android', 't9'), ('windows', 'rime_ice')]:
        job = out / platform
        shared = job / 'shared'
        shared.mkdir(parents=True)
        for path in (MIG / 'shared-ice').glob('*.yaml'):
            if not path.name.endswith('.dict.yaml'):
                shutil.copyfile(path, shared / path.name)
        for name in lock['sources']:
            (shared / name).parent.mkdir(exist_ok=True)
            shutil.copyfile(SOURCE / name, shared / name)
        subprocess.run([sys.executable, '-X', 'utf8', Path(__file__).resolve(),
                        platform], cwd=job, check=True)
        build = job / 'user/build'
        common, info = snapshot(build, scheme)
        compare('common', lock['common'], common)
        for key in ('compiler', 'version', 'schema'):
            compare(key, lock[platform][key], info[key])
        ref = PHONE if platform == 'android' else Path(os.environ['APPDATA']) / 'Rime/build'
        if platform == 'android':
            assets = job / 'assets/dict'
            assets.mkdir(parents=True)
            for path in build.iterdir():
                if path.suffix == '.yaml':
                    lines = path.read_text('utf8').splitlines()
                    text = '\n'.join(x for x in lines if 'lua_translator@' not in x and 'simplifier@' not in x)
                    (assets / path.name).write_text(text+'\n', 'utf8')
                elif path.suffix == '.bin':
                    shutil.copyfile(path, assets / path.name)
            build = assets
        expected = dict(lock[platform]['files'])
        for name in ('melt_eng.prism.bin', scheme+'.schema.yaml', 'melt_eng.schema.yaml'):
            expected[name] = digest(ref / name)
        if platform == 'android':
            expected['default.yaml'] = digest(ref / 'default.yaml')
        diff = [name for name, sha in expected.items() if digest(build / name) != sha]
        print(platform, 'differences', diff, flush=True)
        differences.extend(diff)
    if differences:
        raise SystemExit('Rebuild differs from baseline')


if __name__ == '__main__':
    if len(sys.argv) == 1:
        rebuild()
    elif sys.argv[1] in ('android', 'windows') and Path.cwd().parent.parent == ART:
        compile_schema(sys.argv[1])
    else:
        raise SystemExit('Run without arguments')
