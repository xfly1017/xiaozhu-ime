"""Check shared Rime inputs and platform-specific build snapshots."""
import argparse
import hashlib
import json
import os
from pathlib import Path

import yaml

HERE = Path(__file__).resolve().parent
ART = HERE.parent / '.artifacts'
MIG = ART / 'rime-migration'
SOURCE = MIG / 'upstream/rime-ice'
PHONE = ART / 'droid9/assets/dict'
LOCK = HERE / 'rime-baseline.json'
TABLES = ('rime_ice', 'melt_eng')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def sources(base):
    result = {}
    for name in TABLES:
        entry = name + '.dict.yaml'
        header = (base / entry).read_text('utf8').split('\n...', 1)[0]
        imports = yaml.safe_load(header)['import_tables']
        for item in [name, *imports]:
            path = item + '.dict.yaml'
            result[path] = digest(base / path)
    return result


def snapshot(base, scheme):
    path = base / (scheme + '.schema.yaml')
    data = yaml.safe_load(path.read_text('utf8'))
    required = json.loads(LOCK.read_text('utf8'))['required_algebra']
    missing = set(required).difference(data['speller']['algebra'])
    if missing:
        raise ValueError(f'{scheme} missing shared spelling rules: {sorted(missing)}')
    common = {}
    for section in ('translator', 'melt_eng'):
        block = data[section]
        common[section] = {k: block[k] for k in
                           ('dictionary', 'initial_quality', 'enable_sentence', 'enable_completion')
                           if k in block}
    files = [f'{name}.{kind}.bin' for name in TABLES for kind in ('table', 'reverse')]
    return common, {
        'compiler': data['__build_info']['rime_version'],
        'schema': data['schema']['schema_id'],
        'version': data['schema']['version'],
        'files': {f: digest(base / f) for f in files + [scheme + '.prism.bin']},
    }


def compare(label, expected, actual):
    if expected != actual:
        if isinstance(expected, dict) and isinstance(actual, dict):
            for key in sorted(expected.keys() | actual.keys()):
                compare(f'{label}/{key}', expected.get(key), actual.get(key))
        raise ValueError(f'Rime baseline mismatch: {label}')


def main():
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--candidate', action='store_true')
    mode.add_argument('--phone-only', action='store_true')
    args = parser.parse_args()
    common, phone = snapshot(PHONE, 't9')
    current = {'common': common, 'android': phone}
    if not args.phone_only:
        win = Path(os.environ['APPDATA']) / 'Rime'
        current['sources'] = sources(SOURCE)
        for base in (MIG / 'shared-ice', win):
            compare(str(base), current['sources'], sources(base))
        desktop, current['windows'] = snapshot(win / 'build', 'rime_ice')
        compare('common', common, desktop)
    if args.candidate:
        print(json.dumps(current, indent=2))
        return
    expected = json.loads(LOCK.read_text('utf8'))
    for key, value in current.items():
        compare(key, expected[key], value)
    print('Rime baseline OK:', ', '.join(current))


if __name__ == '__main__':
    main()
