"""Prepare local source/notices evidence. This is not a legal release approval."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT.parent / 'FocusInput-Core'
BASE = CORE / 'build/mature-engine-baseline'
OUT = ROOT / 'build-mature-adapter/distribution'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(destination=OUT):
    destination.mkdir(parents=True, exist_ok=True)
    notices = destination / 'licenses'
    notices.mkdir(exist_ok=True)
    license_sources = {
        'libime': BASE / 'libime-edit-graph/LICENSES',
        'kenlm': BASE / 'libime-edit-graph/src/libime/core/kenlm',
        'runtime': BASE / 'msys2/clang64/share/licenses',
    }
    runtime_packages = {'libc++', 'dlfcn', 'gettext-runtime', 'libiconv',
                        'libuv', 'libwinpthread', 'zstd', 'crt', 'headers'}
    for group, folder in license_sources.items():
        for path in sorted(folder.rglob('*')):
            if not path.is_file():
                continue
            relative = path.relative_to(folder)
            if group == 'runtime' and relative.parts[0] not in runtime_packages:
                continue
            if not any(word in path.name.upper() for word in ('LICENSE', 'COPYING', 'COPYRIGHT')):
                continue
            target = notices / group / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, target)

    source_files = []
    for folder, prefix in [(BASE / 'libime-edit-graph', 'libime'),
                           (CORE / 'tools/mature_native', 'bridge')]:
        for path in sorted(folder.rglob('*')):
            if not path.is_file() or '.git' in path.relative_to(folder).parts:
                continue
            # Only the third-party library tree and explicit bridge source types.
            if prefix == 'bridge' and path.suffix not in {'.cpp', '.h', '.hpp', '.txt'}:
                continue
            source_files.append((path, prefix + '/' + path.relative_to(folder).as_posix()))
    for name in ['build_mature_native.py', 'prepare_mature_toolchain.py']:
        source_files.append((CORE / 'tools' / name, 'build/' + name))
    changed = []
    upstream = BASE / 'libime-1.1.14'
    modified = BASE / 'libime-edit-graph'
    for path in sorted((modified / 'src').rglob('*')):
        original = upstream / path.relative_to(modified)
        if path.is_file() and original.is_file() and digest(path) != digest(original):
            changed.append(path.relative_to(modified).as_posix())
    archive = destination / 'mature-kernel-source.zip'
    with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED) as output:
        for path, name in source_files:
            output.write(path, name)
    manifest_path = ROOT / 'build-mature-adapter/stage/runtime-manifest.json'
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    blockers = [
        'Fcitx5Utils 5.1.19 exact SDK corresponding source/build configuration not bundled.',
        'Bundled libintl/libiconv exact corresponding sources not bundled.',
        'sc.dict/zh_CN.lm plugin binaries not yet mapped to exact licensed source data/build.',
        'en_dict-20121020 archive contains no explicit license; authorization unresolved.',
        'Fallback AOSP/Jieba/shared dictionaries and word-model assets need release inventory.',
        'Bridge copyright/license designation and modified-library per-file change notices pending.',
        'Compatible modified DLL replacement and end-user license exception not yet verified.',
        'Source rebuild still requires external SDK/toolchain; instructions need clean-machine validation.',
        'Source snapshot is current working tree; exact installed binary/source correspondence not certified.',
    ]
    report = dict(schema=1, date='2026-11-02', publicReleaseReady=False,
                  policy='Dynamic library; product source excluded; no AGPL JS/WASM runtime.',
                  sourceArchive=dict(file=archive.name, sha256=digest(archive)),
                  sources=[dict(path=name, sha256=digest(path)) for path, name in source_files],
                  modifiedLibimeFiles=changed,
                  runtime=manifest, blockers=blockers)
    (destination / 'distribution-status.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    shutil.copy2(ROOT / 'docs/mature-distribution-policy.md', destination / 'README.md')
    print('SOURCE_FILES', len(source_files), 'MODIFIED_LIBIME_FILES', len(changed))
    print('PUBLIC_RELEASE_READY', False, 'BLOCKERS', len(blockers))
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check-public-release', action='store_true')
    arguments = parser.parse_args()
    status = prepare()
    if arguments.check_public_release and not status['publicReleaseReady']:
        raise SystemExit('Public release blocked: see distribution-status.json')
