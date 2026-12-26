"""Read-only baseline for the pinned libime 1.1.14 kernel.

`write` records hashes. `check` exits non-zero on mismatch.
`self-test` mutates a temporary copy and a temporary source excerpt.
Nothing here installs a kernel or reads user learning files.
"""
import argparse
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / 'build/mature-engine-baseline'
BASELINE = ROOT / 'docs/libime-baseline.json'
UPSTREAM = BASE / 'libime-1.1.14'
EDIT = BASE / 'libime-edit-graph'
NINE = BASE / 'ninekey-prototype/libime'
COMMIT = '92bf7144d31d42549d35e5db348dc79100cb2074'
KENLM = '4cb443e60b7bf2c0ddf3c745378f76cb59e254e5'
FCITX_X86 = '84f5970f7c2213b9a9d3c8eb9a92fc014694ce47'

EDIT_FILES = [
    'src/libime/pinyin/pinyinencoder.h',
    'src/libime/pinyin/pinyincorrectionprofile.h',
    'src/libime/pinyin/pinyincorrectionprofile.cpp',
    'src/libime/pinyin/pinyinencoder.cpp',
    'src/libime/pinyin/pinyindictionary.cpp',
    'src/libime/pinyin/pinyincontext.cpp',
    'src/libime/core/segmentgraph.cpp',
    'src/libime/core/decoder.cpp',
]
NINE_FILES = [
    'src/libime/pinyin/pinyinencoder.h',
    'src/libime/pinyin/pinyincorrectionprofile.h',
    'src/libime/pinyin/pinyincorrectionprofile.cpp',
    'src/libime/pinyin/pinyinencoder.cpp',
    'src/libime/pinyin/pinyindictionary.cpp',
    'src/libime/pinyin/pinyinmatchstate.cpp',
    'src/libime/pinyin/pinyincontext.cpp',
]
DRIFT_FILES = ['src/libime/core/segmentgraph.cpp']
SYNCED_CORE = ['src/libime/core/decoder.cpp']
BRIDGE = [
    'tools/mature_native/bridge.h',
    'tools/mature_native/bridge.cpp',
    'tools/mature_native/learning_store.h',
    'tools/mature_native/CMakeLists.txt',
]
GENERATORS = [
    'tools/prepare_mature_edit_graph.py',
    'tools/prepare_mature_ninekey.py',
    'tools/configure_android_mature.py',
    'tools/build_mature_native.py',
    'tools/build_mature_x86.py',
    'tools/verify_libime_baseline.py',
]
ASSETS = {
    'sc.dict': BASE / 'native-data/sc.dict',
    'zh_CN.lm': BASE / 'native-data/zh_CN.lm',
}
BINARIES = {
    'windows-x64-bridge': BASE / 'native-edit-graph/libmature_session_bridge.dll',
    'windows-x64-pinyin': BASE / 'native-edit-graph/bin/libIMEPinyin.dll',
    'windows-x64-core': BASE / 'native-edit-graph/bin/libIMECore.dll',
    'windows-x86-bridge': BASE / 'native-edit-graph-x86/libmature_session_bridge.dll',
    'windows-x86-pinyin': BASE / 'native-edit-graph-x86/bin/libIMEPinyin.dll',
    'windows-x86-core': BASE / 'native-edit-graph-x86/bin/libIMECore.dll',
}
RECEIPT = ROOT.parent / 'Zhu-IME/.artifacts/android-1.0.5-mature-sync/receipt.json'
PACKAGING = {
    'android-jni': ROOT.parent / 'Zhu-IME/app/src/main/cpp/mature_android_jni.cpp',
    'android-product-inc': ROOT / 'tools/ninekey_eval/android_product.inc',
    'phonetic-extension-inc': ROOT / 'tools/ninekey_eval/phonetic_extension.inc',
    'stage-android': ROOT / 'tools/stage_android_mature_product.py',
    'generated-ninekey-bridge': BASE / 'ninekey-prototype/bridge/bridge.cpp',
}
BUILD_DIRECTORY_COMPONENTS = {'CMakeFiles'}
BUILD_FILE_NAMES = {'CMakeCache.txt', 'cmake_install.cmake'}
BUILD_SUFFIXES = {'.o', '.obj', '.dll', '.so', '.exe', '.a', '.lib', '.ninja'}
ANCHOR = '    L_R = 1 << 20,\n'


def text_hash(path):
    return hashlib.sha256(path.read_text(encoding='utf-8').encode('utf-8')).hexdigest()


def byte_hash(path):
    digest = hashlib.sha256()
    with path.open('rb') as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def require(path):
    if not path.is_file():
        raise SystemExit('missing required file: ' + str(path))
    return path


def git_binary():
    found = shutil.which('git')
    if found:
        return found
    candidate = Path(r'D:\dev\flutter\bin\mingit\cmd\git.exe')
    if candidate.exists():
        return str(candidate)
    raise SystemExit('git executable not found')


def git_text(repo, *args):
    result = subprocess.run([git_binary(), '-C', str(repo), *args], text=True, capture_output=True)
    if result.returncode != 0:
        raise SystemExit((result.stderr or result.stdout).strip() or 'git failed in ' + str(repo))
    return result.stdout


def ignored_untracked_build_output(path):
    normalized = Path(path.replace('\\', '/').strip('"'))
    if any(part in BUILD_DIRECTORY_COMPONENTS for part in normalized.parts):
        return True
    if normalized.name in BUILD_FILE_NAMES:
        return True
    return normalized.suffix.lower() in BUILD_SUFFIXES


def worktree_problems(repo, expected_commit):
    problems = []
    revision = git_text(repo, 'rev-parse', 'HEAD').strip()
    if revision != expected_commit:
        problems.append('revision mismatch in ' + str(repo))
    status = []
    for line in git_text(repo, 'status', '--porcelain=v1', '-uall').splitlines():
        path = line[3:] if len(line) > 3 else line
        if ' -> ' in path:
            path = path.split(' -> ', 1)[1]
        if line.startswith('??') and ignored_untracked_build_output(path):
            continue
        status.append(line)
    if status:
        problems.append('uncommitted source in ' + str(repo) + ': ' + '; '.join(status[:8]))
    return problems


def submodule_problems(repo, expected_commit):
    problems = []
    for line in git_text(repo, 'submodule', 'status', '--recursive').splitlines():
        if not line.strip():
            continue
        if line[0] != ' ':
            problems.append('submodule drift: ' + line.strip())
            continue
        if expected_commit not in line:
            problems.append('submodule commit mismatch: ' + line.strip())
    return problems


def anchor_problems(path):
    if not path.is_file():
        return ['missing patch anchor file']
    if path.read_text(encoding='utf-8').count(ANCHOR) != 1:
        return ['patch anchor changed: L_R']
    return []


def head(path):
    value = path.read_text(encoding='utf-8').strip()
    if not value or len(value) < 7:
        raise SystemExit('unreadable revision: ' + str(path))
    return value


def file_record(path):
    require(path)
    return {'textSha256': text_hash(path), 'byteSha256': byte_hash(path), 'bytes': path.stat().st_size}


def collect():
    upstream = git_text(UPSTREAM, 'rev-parse', 'HEAD').strip()
    kenlm = git_text(UPSTREAM / 'src/libime/core/kenlm', 'rev-parse', 'HEAD').strip()
    fcitx = git_text(BASE / 'fcitx5-utils-source', 'rev-parse', 'HEAD').strip()
    if worktree_problems(UPSTREAM, upstream) or worktree_problems(BASE / 'fcitx5-utils-source', fcitx) or submodule_problems(UPSTREAM, kenlm):
        raise SystemExit('refusing to write a baseline from a dirty upstream worktree')
    if upstream != COMMIT or kenlm != KENLM or fcitx != FCITX_X86:
        raise SystemExit('pinned revision drift while writing the baseline')
    cmake = (UPSTREAM / 'CMakeLists.txt').read_text(encoding='utf-8')
    if 'project(libime VERSION 1.1.14)' not in cmake or 'REQUIRED_FCITX_VERSION 5.1.13' not in cmake:
        raise SystemExit('upstream CMake identity changed')
    edit_manifest = json.loads((BASE / 'edit-graph-patch-manifest.json').read_text(encoding='utf-8'))
    nine_manifest = json.loads((BASE / 'ninekey-prototype/source-manifest.json').read_text(encoding='utf-8'))
    if edit_manifest.get('commit') != COMMIT:
        raise SystemExit('edit-graph manifest commit mismatch')
    record = {
        'schema': 1,
        'date': '2026-12-03',
        'kind': 'kernel-packaging-identity',
        'coverage': [
            'Pinned libime, KenLM and x86 Fcitx commits via git rev-parse.',
            'Tracked and untracked source status, excluding recognized build outputs.',
            'Edit-graph and NineKey patched sources, bridge, generators, packaging inputs.',
            'Dictionary, model, existing Windows DLL identity, historical receipt file.',
        ],
        'notCovered': [
            'This is not a complete production-install baseline.',
            'Binary hashes do not prove the DLL was built from the recorded sources.',
            'Live Program Files and phone installs are not re-read.',
            'TSF product sources and real host acceptance are outside this file.',
        ],
        'limits': [
            'Text hashes use UTF-8 after universal newline conversion, matching the prepare scripts.',
            'Byte hashes are raw file bytes. They can differ when only newlines differ.',
            'Build-product hashes identify existing outputs. They are not a claim of bit-identical rebuilds.',
            'The Android receipt is a historical artifact hash, not a live install verification.',
            'NineKey segmentgraph.cpp and decoder.cpp are pinned as known drift, not as synchronized sources.',
        ],
        'upstream': {
            'name': 'libime',
            'version': '1.1.14',
            'commit': upstream,
            'license': 'LGPL-2.1-or-later',
            'requiredFcitxAtConfigure': '5.1.13',
            'cmake': file_record(UPSTREAM / 'CMakeLists.txt'),
            'licenseFile': file_record(UPSTREAM / 'LICENSES/LGPL-2.1-or-later.txt'),
        },
        'dependencies': {
            'kenlm': {'commit': kenlm, 'licenseNote': 'bundled submodule; retain its license files with libime'},
            'fcitx5utils': {
                'version': '5.1.19',
                'x86SourceCommit': fcitx,
                'x64SdkManifest': file_record(BASE / 'windows-sdk-manifest.json'),
            },
        },
        'bridge': {'abi': 1, 'files': {path: file_record(ROOT / path) for path in BRIDGE}},
        'generators': {path: file_record(ROOT / path) for path in GENERATORS},
        'assets': {},
        'editGraph': {'order': EDIT_FILES, 'files': {}},
        'ninekey': {'order': NINE_FILES, 'files': {}},
        'knownDrift': {},
        'syncedCore': {},
        'binaries': {},
        'historicalReceipt': file_record(RECEIPT),
        'packaging': {name: file_record(path) for name, path in PACKAGING.items()},
        'worktreeExclusions': {
            'appliesTo': 'untracked paths only',
            'directoryComponents': sorted(BUILD_DIRECTORY_COMPONENTS),
            'fileNames': sorted(BUILD_FILE_NAMES),
            'suffixes': sorted(BUILD_SUFFIXES),
        },
    }
    for name, path in ASSETS.items():
        require(path)
        record['assets'][name] = {'byteSha256': byte_hash(path), 'bytes': path.stat().st_size}
    manifest_assets = json.loads((BASE / 'native-data/manifest.json').read_text(encoding='utf-8'))
    for key, name in (('share/libime/sc.dict', 'sc.dict'), ('lib/libime/zh_CN.lm', 'zh_CN.lm')):
        if manifest_assets[key]['sha256'] != record['assets'][name]['byteSha256']:
            raise SystemExit('asset manifest does not match file bytes: ' + name)
        if manifest_assets[key]['bytes'] != record['assets'][name]['bytes']:
            raise SystemExit('asset manifest size does not match: ' + name)
    for relative in EDIT_FILES:
        record['editGraph']['files'][relative] = file_record(EDIT / relative)
    for relative in NINE_FILES:
        record['ninekey']['files'][relative] = file_record(NINE / relative)
        expected = nine_manifest[Path(relative).name]['prototype']
        if expected != record['ninekey']['files'][relative]['textSha256']:
            raise SystemExit('ninekey manifest text hash mismatch: ' + relative)
    for name, meta in edit_manifest['files'].items():
        relative = ('src/libime/' + name[3:]) if name.startswith('../') else 'src/libime/pinyin/' + name
        actual = record['editGraph']['files'].get(relative)
        if not actual or actual['textSha256'] != meta['patched_sha256']:
            raise SystemExit('edit-graph manifest text hash mismatch: ' + name)
    for relative in SYNCED_CORE:
        edit_hash = text_hash(EDIT / relative)
        nine_hash = text_hash(NINE / relative)
        if edit_hash != nine_hash:
            raise SystemExit('core file diverged outside the known drift list: ' + relative)
        record['syncedCore'][relative] = {'textSha256': edit_hash}
    for relative in DRIFT_FILES:
        edit_hash = text_hash(EDIT / relative)
        nine_hash = text_hash(NINE / relative)
        if edit_hash == nine_hash:
            raise SystemExit('expected source drift disappeared; update the baseline deliberately: ' + relative)
        record['knownDrift'][relative] = {
            'editGraphTextSha256': edit_hash,
            'ninekeyTextSha256': nine_hash,
            'reason': 'NineKey copy is not refreshed for files outside its patch list.',
        }
    for name, path in BINARIES.items():
        require(path)
        record['binaries'][name] = {'byteSha256': byte_hash(path), 'bytes': path.stat().st_size}
    return record


def check_record(record, packaging_paths=None, asset_paths=None, binary_paths=None):
    packaging_paths = packaging_paths or PACKAGING
    asset_paths = asset_paths or ASSETS
    binary_paths = binary_paths or BINARIES
    errors = []

    def fail(message):
        errors.append(message)

    if record.get('schema') != 1 or record.get('upstream', {}).get('commit') != COMMIT:
        fail('baseline identity is not the pinned 1.1.14 commit')
    try:
        errors.extend(worktree_problems(UPSTREAM, record['upstream']['commit']))
        errors.extend(submodule_problems(UPSTREAM, record['dependencies']['kenlm']['commit']))
        errors.extend(worktree_problems(BASE / 'fcitx5-utils-source', record['dependencies']['fcitx5utils']['x86SourceCommit']))
        errors.extend('upstream ' + item for item in anchor_problems(UPSTREAM / 'src/libime/pinyin/pinyinencoder.h'))
    except SystemExit as error:
        fail(str(error))
    for path, expected in record['bridge']['files'].items():
        compare_file(ROOT / path, expected, 'bridge ' + path, fail)
    for path, expected in record['generators'].items():
        compare_file(ROOT / path, expected, 'generator ' + path, fail)
    for relative, expected in record['editGraph']['files'].items():
        compare_file(EDIT / relative, expected, 'edit-graph ' + relative, fail)
    for relative, expected in record['ninekey']['files'].items():
        compare_file(NINE / relative, expected, 'ninekey ' + relative, fail)
    for relative, expected in record.get('syncedCore', {}).items():
        if text_hash(EDIT / relative) != expected['textSha256'] or text_hash(NINE / relative) != expected['textSha256']:
            fail('synced core file changed: ' + relative)
    for relative, expected in record['knownDrift'].items():
        if text_hash(EDIT / relative) != expected['editGraphTextSha256']:
            fail('known drift edit-graph side changed: ' + relative)
        if text_hash(NINE / relative) != expected['ninekeyTextSha256']:
            fail('known drift ninekey side changed: ' + relative)
    for name, expected in record['assets'].items():
        path = asset_paths[name]
        if not path.is_file() or byte_hash(path) != expected['byteSha256'] or path.stat().st_size != expected['bytes']:
            fail('asset mismatch: ' + name)
    for name, expected in record['binaries'].items():
        path = binary_paths[name]
        if not path.is_file() or byte_hash(path) != expected['byteSha256'] or path.stat().st_size != expected['bytes']:
            fail('build product mismatch: ' + name)
    compare_file(RECEIPT, record['historicalReceipt'], 'historical receipt', fail)
    compare_file(UPSTREAM / 'CMakeLists.txt', record['upstream']['cmake'], 'upstream cmake', fail)
    compare_file(UPSTREAM / 'LICENSES/LGPL-2.1-or-later.txt', record['upstream']['licenseFile'], 'license', fail)
    compare_file(BASE / 'windows-sdk-manifest.json', record['dependencies']['fcitx5utils']['x64SdkManifest'], 'x64 sdk manifest', fail)
    for name, expected in record.get('packaging', {}).items():
        compare_file(packaging_paths[name], expected, 'packaging ' + name, fail)
    return errors


def compare_file(path, expected, label, fail):
    if not path.is_file():
        fail('missing ' + label)
        return
    if 'textSha256' in expected and text_hash(path) != expected['textSha256']:
        fail('text hash mismatch: ' + label)
    if byte_hash(path) != expected['byteSha256'] or path.stat().st_size != expected['bytes']:
        fail('byte hash mismatch: ' + label)


def compare_rebuild(edit_graph, ninekey):
    record = json.loads(BASELINE.read_text(encoding='utf-8'))
    errors = []
    for relative, expected in record['editGraph']['files'].items():
        path = Path(edit_graph) / relative
        if not path.is_file() or text_hash(path) != expected['textSha256']:
            errors.append('rebuild edit-graph text mismatch: ' + relative)
    for relative, expected in record['ninekey']['files'].items():
        path = Path(ninekey) / relative
        if not path.is_file() or text_hash(path) != expected['textSha256']:
            errors.append('rebuild ninekey text mismatch: ' + relative)
    for relative, expected in record.get('syncedCore', {}).items():
        path = Path(ninekey) / relative
        if not path.is_file() or text_hash(path) != expected['textSha256']:
            errors.append('rebuild ninekey lost synced core file: ' + relative)
    for relative, expected in record['knownDrift'].items():
        path = Path(ninekey) / relative
        if not path.is_file():
            errors.append('rebuild ninekey missing ' + relative)
            continue
        fresh = text_hash(path)
        if fresh == expected['ninekeyTextSha256']:
            errors.append('fresh ninekey unexpectedly kept stale ' + relative)
        if fresh != expected['editGraphTextSha256']:
            errors.append('fresh ninekey did not inherit edit-graph ' + relative)
    return errors


def require_detected(errors, token):
    if not any(token in item for item in errors):
        raise SystemExit('fault was not detected (' + token + '): ' + ' | '.join(errors))


def self_test():
    live = json.loads(require(BASELINE).read_text(encoding='utf-8'))
    live_errors = check_record(live)
    if live_errors:
        raise SystemExit('live baseline failed before fault injection:\n' + '\n'.join(live_errors))
    git = git_binary()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        repo = root / 'upstream'
        subprocess.check_call([git, 'init', str(repo)], stdout=subprocess.DEVNULL)
        source = repo / 'src.cpp'
        source.write_text('int ready(){return 1;}\n', encoding='utf-8')
        subprocess.check_call([git, '-C', str(repo), 'add', 'src.cpp'], stdout=subprocess.DEVNULL)
        subprocess.check_call([git, '-C', str(repo), '-c', 'user.email=baseline@example.invalid', '-c', 'user.name=baseline', 'commit', '-m', 'base'], stdout=subprocess.DEVNULL)
        revision = git_text(repo, 'rev-parse', 'HEAD').strip()
        if worktree_problems(repo, revision):
            raise SystemExit('clean synthetic worktree was rejected')
        source.write_text('int ready(){return 2;}\n', encoding='utf-8')
        require_detected(worktree_problems(repo, revision), 'uncommitted source')
        source.write_text('int ready(){return 1;}\n', encoding='utf-8')
        if worktree_problems(repo, revision):
            raise SystemExit('restored synthetic worktree still fails')
        child = root / 'child'
        subprocess.check_call([git, 'init', str(child)], stdout=subprocess.DEVNULL)
        (child / 'readme.txt').write_text('child\n', encoding='utf-8')
        subprocess.check_call([git, '-C', str(child), 'add', 'readme.txt'], stdout=subprocess.DEVNULL)
        subprocess.check_call([git, '-C', str(child), '-c', 'user.email=baseline@example.invalid', '-c', 'user.name=baseline', 'commit', '-m', 'child'], stdout=subprocess.DEVNULL)
        parent = root / 'parent'
        subprocess.check_call([git, 'init', str(parent)], stdout=subprocess.DEVNULL)
        subprocess.check_call([git, '-C', str(parent), '-c', 'protocol.file.allow=always', 'submodule', 'add', child.as_uri(), 'child'], stdout=subprocess.DEVNULL)
        subprocess.check_call([git, '-C', str(parent), '-c', 'user.email=baseline@example.invalid', '-c', 'user.name=baseline', 'commit', '-m', 'add-child'], stdout=subprocess.DEVNULL)
        child_revision = git_text(child, 'rev-parse', 'HEAD').strip()
        if submodule_problems(parent, child_revision):
            raise SystemExit('matching synthetic submodule was rejected')
        cloned = parent / 'child'
        (cloned / 'readme.txt').write_text('moved\n', encoding='utf-8')
        subprocess.check_call([git, '-C', str(cloned), 'add', 'readme.txt'], stdout=subprocess.DEVNULL)
        subprocess.check_call([git, '-C', str(cloned), '-c', 'user.email=baseline@example.invalid', '-c', 'user.name=baseline', 'commit', '-m', 'move'], stdout=subprocess.DEVNULL)
        require_detected(submodule_problems(parent, child_revision), 'submodule drift')
        header = root / 'pinyinencoder.h'
        shutil.copyfile(UPSTREAM / 'src/libime/pinyin/pinyinencoder.h', header)
        if anchor_problems(header):
            raise SystemExit('copied anchor file was rejected')
        header.write_text(header.read_text(encoding='utf-8').replace(ANCHOR, '    L_R = 1 << 99,\n', 1), encoding='utf-8')
        require_detected(anchor_problems(header), 'patch anchor')
        jni = root / 'jni.cpp'
        shutil.copyfile(PACKAGING['android-jni'], jni)
        packaging = dict(PACKAGING)
        packaging['android-jni'] = jni
        jni.write_bytes(jni.read_bytes() + b'\n')
        require_detected(check_record(live, packaging_paths=packaging), 'packaging android-jni')
        shutil.copyfile(PACKAGING['android-jni'], jni)
        if any('android-jni' in item for item in check_record(live, packaging_paths=packaging)):
            raise SystemExit('restored JNI copy still fails')
        asset = root / 'sc.dict'
        shutil.copyfile(ASSETS['sc.dict'], asset)
        assets = dict(ASSETS)
        assets['sc.dict'] = asset
        data = bytearray(asset.read_bytes())
        data[-1] ^= 0x5A
        asset.write_bytes(data)
        require_detected(check_record(live, asset_paths=assets), 'asset mismatch: sc.dict')
        shutil.copyfile(ASSETS['sc.dict'], asset)
        binary = root / 'bridge.dll'
        shutil.copyfile(BINARIES['windows-x64-bridge'], binary)
        binaries = dict(BINARIES)
        binaries['windows-x64-bridge'] = binary
        blob = bytearray(binary.read_bytes())
        blob[-1] ^= 0x5A
        binary.write_bytes(blob)
        require_detected(check_record(live, binary_paths=binaries), 'build product mismatch: windows-x64-bridge')
        missing = dict(PACKAGING)
        missing['android-jni'] = root / 'missing-jni.cpp'
        require_detected(check_record(live, packaging_paths=missing), 'missing packaging android-jni')
        rules = root / 'rules'
        subprocess.check_call([git, 'init', str(rules)], stdout=subprocess.DEVNULL)
        tracked = rules / 'tracked.dll'
        tracked.write_bytes(b'old')
        source_name = rules / 'proto.o.cpp'
        source_name.write_text('int value;\n', encoding='utf-8')
        subprocess.check_call([git, '-C', str(rules), 'add', 'tracked.dll', 'proto.o.cpp'], stdout=subprocess.DEVNULL)
        subprocess.check_call([git, '-C', str(rules), '-c', 'user.email=baseline@example.invalid', '-c', 'user.name=baseline', 'commit', '-m', 'rules'], stdout=subprocess.DEVNULL)
        revision = git_text(rules, 'rev-parse', 'HEAD').strip()
        (rules / 'CMakeFiles').mkdir()
        (rules / 'CMakeFiles' / 'cache.txt').write_text('build\n', encoding='utf-8')
        (rules / 'foo.o').write_bytes(b'obj')
        if worktree_problems(rules, revision):
            raise SystemExit('untracked build outputs were reported')
        (rules / 'proto.o.notes').write_text('source\n', encoding='utf-8')
        require_detected(worktree_problems(rules, revision), 'proto.o.notes')
        (rules / 'proto.o.notes').unlink()
        tracked.write_bytes(b'new')
        require_detected(worktree_problems(rules, revision), 'tracked.dll')
        tracked.write_bytes(b'old')
        subprocess.check_call([git, '-C', str(rules), 'add', 'tracked.dll'], stdout=subprocess.DEVNULL)
        (rules / 'added.cpp').write_text('int added;\n', encoding='utf-8')
        require_detected(worktree_problems(rules, revision), 'added.cpp')
        (rules / 'added.cpp').unlink()
        source_name.unlink()
        require_detected(worktree_problems(rules, revision), 'proto.o.cpp')
        subprocess.check_call([git, '-C', str(rules), 'checkout', '--', 'proto.o.cpp'], stdout=subprocess.DEVNULL)
        subprocess.check_call([git, '-C', str(rules), 'mv', 'proto.o.cpp', 'renamed.cpp'], stdout=subprocess.DEVNULL)
        require_detected(worktree_problems(rules, revision), 'renamed.cpp')
    if check_record(live):
        raise SystemExit('live baseline failed after synthetic faults')
    print('SELF_TEST_PASS')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('command', choices=('write', 'check', 'self-test', 'compare-rebuild'))
    parser.add_argument('--edit-graph')
    parser.add_argument('--ninekey')
    options = parser.parse_args()
    if options.command == 'write':
        record = collect()
        BASELINE.write_text(json.dumps(record, indent=2), encoding='utf-8')
        print('WROTE', BASELINE)
        return
    if options.command == 'check':
        errors = check_record(json.loads(require(BASELINE).read_text(encoding='utf-8')))
        if errors:
            print('\n'.join(errors))
            raise SystemExit(1)
        print('BASELINE_OK')
        return
    if options.command == 'self-test':
        self_test()
        return
    if not options.edit_graph or not options.ninekey:
        raise SystemExit('compare-rebuild requires --edit-graph and --ninekey')
    errors = compare_rebuild(options.edit_graph, options.ninekey)
    if errors:
        print('\n'.join(errors))
        raise SystemExit(1)
    print('REBUILD_TEXT_OK')


if __name__ == '__main__':
    main()
