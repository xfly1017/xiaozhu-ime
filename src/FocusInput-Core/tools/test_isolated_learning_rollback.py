"""Cross-build learning rollback. Each build is loaded only in its own process."""
import ctypes as C
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / 'build/mature-engine-baseline'
ALLOWED = [BASE / 'windows-sdk/bin', BASE / 'msys2/clang64/bin']
PHRASE = ('随喜赞叹', "sui'xi'zan'tan", 'suixizantan')


def sha(path):
    digest = hashlib_sha(path)
    return digest


def hashlib_sha(path):
    import hashlib
    digest = hashlib.sha256()
    with path.open('rb') as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def loaded_identity(build):
    kernel = C.WinDLL('kernel32', use_last_error=True)
    psapi = C.WinDLL('psapi', use_last_error=True)
    modules = (C.c_void_p * 1024)()
    needed = C.c_ulong()
    psapi.EnumProcessModules.argtypes = [C.c_void_p, C.POINTER(C.c_void_p), C.c_ulong, C.POINTER(C.c_ulong)]
    psapi.EnumProcessModules.restype = C.c_int
    kernel.GetModuleFileNameW.argtypes = [C.c_void_p, C.c_wchar_p, C.c_ulong]
    if not psapi.EnumProcessModules(kernel.GetCurrentProcess(), modules, C.sizeof(modules), C.byref(needed)):
        raise RuntimeError('EnumProcessModules failed')
    names = {}
    for index in range(needed.value // C.sizeof(C.c_void_p)):
        buffer = C.create_unicode_buffer(32768)
        if kernel.GetModuleFileNameW(modules[index], buffer, len(buffer)):
            path = Path(buffer.value)
            if path.name.lower() in {'libmature_session_bridge.dll', 'libimecore.dll', 'libimepinyin.dll'}:
                names[path.name.lower()] = {'path': str(path.resolve()), 'sha256': hashlib_sha(path)}
    expected = {
        'libmature_session_bridge.dll': build / 'libmature_session_bridge.dll',
        'libimecore.dll': build / 'bin/libIMECore.dll',
        'libimepinyin.dll': build / 'bin/libIMEPinyin.dll',
    }
    for name, path in expected.items():
        actual = names.get(name)
        if not actual or Path(actual['path']) != path.resolve() or actual['sha256'] != hashlib_sha(path):
            raise RuntimeError('module identity mismatch: ' + name)
    return names


def bind(dll):
    P, N = C.c_void_p, C.c_size_t
    for name, args, result in (
        ('create', [C.c_char_p] * 3, P), ('destroy', [P], None), ('clear', [P], C.c_int),
        ('type', [P, C.c_char_p], C.c_int), ('set_correction', [P, C.c_int], C.c_int),
        ('count', [P], N), ('generation', [P], C.c_uint64), ('text', [P, C.c_int, N, P, N], N),
        ('candidate_end', [P, N], N), ('select', [P, N, C.c_uint64], C.c_int),
        ('ack_commit', [P, C.c_int], C.c_int), ('save', [P, C.c_char_p], C.c_int),
        ('learning_merge', [C.c_char_p, C.c_char_p], C.c_int),
        ('learning_export', [C.c_char_p, P, N], N),
        ('learning_forget', [C.c_char_p, C.c_char_p, C.c_char_p], C.c_int),
        ('error', [P, N], N)):
        fn = getattr(dll, 'fm_' + name)
        fn.argtypes, fn.restype = args, result
    return dll


def open_dll(build):
    build = Path(build).resolve()
    os.environ['PATH'] = ';'.join(str(item) for item in [build, build / 'bin', *ALLOWED])
    for item in [build, build / 'bin', *ALLOWED]:
        os.add_dll_directory(str(item))
    dll = bind(C.CDLL(str(build / 'libmature_session_bridge.dll')))
    identity = loaded_identity(build)
    return dll, identity


def export_counts(dll, folder):
    size = dll.fm_learning_export(str(folder).encode(), None, 0)
    buffer = C.create_string_buffer(size)
    dll.fm_learning_export(str(folder).encode(), buffer, size)
    counts = {}
    for line in buffer.value.decode().splitlines():
        if line.startswith('W\t'):
            fields = line.split('\t')
            counts[(fields[1], fields[2])] = int(fields[6])
    return counts


def learn_once(dll, folder):
    session = dll.fm_create(str(BASE / 'native-data/sc.dict').encode(), str(BASE / 'native-data/zh_CN.lm').encode(), str(folder).encode())
    if not session:
        raise RuntimeError('create failed')
    try:
        assert dll.fm_clear(session) and dll.fm_set_correction(session, 2) and dll.fm_type(session, PHRASE[2].encode())
        chosen = None
        for index in range(dll.fm_count(session)):
            size = dll.fm_text(session, 3, index, None, 0)
            buffer = C.create_string_buffer(size)
            dll.fm_text(session, 3, index, buffer, size)
            if buffer.value.decode() == PHRASE[0] and int(dll.fm_candidate_end(session, index)) == len(PHRASE[2]):
                chosen = index
                break
        if chosen is None:
            raise RuntimeError('phrase not offered')
        assert dll.fm_select(session, chosen, dll.fm_generation(session))
        assert dll.fm_ack_commit(session, 1)
        saved = dll.fm_save(session, str(folder).encode())
        return saved
    finally:
        dll.fm_destroy(session)


def queue_without_save(dll, folder):
    session = dll.fm_create(str(BASE / 'native-data/sc.dict').encode(), str(BASE / 'native-data/zh_CN.lm').encode(), str(folder).encode())
    assert dll.fm_clear(session) and dll.fm_set_correction(session, 2) and dll.fm_type(session, PHRASE[2].encode())
    for index in range(dll.fm_count(session)):
        size = dll.fm_text(session, 3, index, None, 0)
        buffer = C.create_string_buffer(size)
        dll.fm_text(session, 3, index, buffer, size)
        if buffer.value.decode() == PHRASE[0] and int(dll.fm_candidate_end(session, index)) == len(PHRASE[2]):
            assert dll.fm_select(session, index, dll.fm_generation(session))
            assert dll.fm_ack_commit(session, 1)
            return session
    raise RuntimeError('phrase not offered')


def lock_file(path):
    generic_read = 0x80000000
    existing = 3
    create = C.windll.kernel32.CreateFileW
    create.restype = C.c_void_p
    handle = create(str(path), generic_read, 1, None, existing, 0, None)
    if handle in (None, C.c_void_p(-1).value):
        raise RuntimeError('lock failed')
    return handle


def worker():
    build, folder, action = Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]
    dll, identity = open_dll(build)
    key = (PHRASE[0].encode().hex(), PHRASE[1])
    result = {'identity': identity}
    if action == 'init':
        assert dll.fm_learning_merge(str(folder).encode(), b'focus-mature-learning-v1\n')
        result['count'] = export_counts(dll, folder).get(key, 0)
    elif action == 'learn':
        result['saved'] = learn_once(dll, folder)
        result['count'] = export_counts(dll, folder).get(key, 0)
    elif action == 'count':
        result['count'] = export_counts(dll, folder).get(key, 0)
        result['files'] = sorted(path.name for path in folder.iterdir())
    elif action == 'fail-before-word-commit':
        before = export_counts(dll, folder).get(key, 0)
        session = queue_without_save(dll, folder)
        handle = lock_file(folder / 'words.sync')
        try:
            result['saved'] = dll.fm_save(session, str(folder).encode())
        finally:
            C.windll.kernel32.CloseHandle(handle)
            dll.fm_destroy(session)
        result['count'] = export_counts(dll, folder).get(key, 0)
        result['unchanged'] = result['count'] == before
    elif action in ('same-session-before', 'same-session-after'):
        before = export_counts(dll, folder).get(key, 0)
        session = queue_without_save(dll, folder)
        target = 'words.sync' if action.endswith('before') else 'learning.snapshot'
        handle = lock_file(folder / target)
        try:
            failed = dll.fm_save(session, str(folder).encode())
        finally:
            C.windll.kernel32.CloseHandle(handle)
        try:
            intermediate = export_counts(dll, folder).get(key, 0)
            retried = dll.fm_save(session, str(folder).encode())
            after = export_counts(dll, folder).get(key, 0)
            idle = dll.fm_save(session, str(folder).encode())
            final = export_counts(dll, folder).get(key, 0)
            result['valid'] = (failed == 0 and retried == 1 and idle == 1
                and intermediate == before + (0 if target == 'words.sync' else 1)
                and after == before + 1 and final == after)
            result['counts'] = [before, intermediate, after, final]
        finally:
            dll.fm_destroy(session)
    elif action == 'retry':
        result['saved'] = learn_once(dll, folder)
        result['count'] = export_counts(dll, folder).get(key, 0)
    elif action == 'fail-after-word-commit':
        session = queue_without_save(dll, folder)
        handle = lock_file(folder / 'learning.snapshot')
        try:
            result['saved'] = dll.fm_save(session, str(folder).encode())
        finally:
            C.windll.kernel32.CloseHandle(handle)
            dll.fm_destroy(session)
        result['count'] = export_counts(dll, folder).get(key, 0)
    elif action == 'compact':
        lab = folder / 'capacity'
        lab.mkdir(exist_ok=True)
        lines = ['focus-mature-learning-v1\n']
        for index in range(10000):
            word = chr(0x4E00 + (index % 80)) + chr(0x5000 + (index // 80)) + '字字字'
            lines.append('W\t%s\ta\'a\'a\'a\'a\t0\t-\t%s\t1\n' % (word.encode().hex(), 'ab' * 16))
        if not dll.fm_learning_merge(str(lab).encode(), ''.join(lines).encode()):
            size = dll.fm_error(None, 0)
            buffer = C.create_string_buffer(size or 1)
            if size:
                dll.fm_error(buffer, size)
            raise RuntimeError(buffer.value.decode() or 'merge failed')
        session = dll.fm_create(str(BASE / 'native-data/sc.dict').encode(), str(BASE / 'native-data/zh_CN.lm').encode(), str(lab).encode())
        result['saved'] = dll.fm_save(session, str(lab).encode())
        dll.fm_destroy(session)
        result['files'] = sorted(path.name for path in lab.iterdir())
        result['lab'] = str(lab)
    elif action == 'forget':
        stale = (folder / 'words.sync').read_bytes()
        assert dll.fm_learning_forget(str(folder).encode(), PHRASE[0].encode(), PHRASE[1].encode())
        assert dll.fm_learning_merge(str(folder).encode(), stale)
        result['count'] = export_counts(dll, folder).get(key, 0)
    else:
        raise RuntimeError('unknown action')
    print(json.dumps(result, ensure_ascii=True))


def run(build, folder, action):
    env = os.environ.copy()
    env['PATH'] = ';'.join(str(item) for item in [Path(build), Path(build) / 'bin', *ALLOWED])
    completed = subprocess.run([sys.executable, '-X', 'utf8', str(Path(__file__).resolve()), '--worker', str(build), str(folder), action], env=env, text=True, capture_output=True)
    if completed.returncode != 0:
        raise RuntimeError(completed.stderr[-2000:] or completed.stdout[-2000:])
    return json.loads(completed.stdout)

def main():
    if len(sys.argv) > 1 and sys.argv[1] == '--worker':
        worker()
        return
    old, new, report_path = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    checks = {}
    with tempfile.TemporaryDirectory() as folder:
        profile = Path(folder) / 'profile'
        profile.mkdir()
        first = run(old, profile, 'init')
        learned = run(old, profile, 'learn')
        checks['old-saved'] = learned['count'] == 1 and learned['identity']['libimecore.dll']['path'].startswith(str(old))
        continued = run(new, profile, 'learn')
        checks['new-continues'] = continued['count'] == 2 and bool(continued['identity']['libimepinyin.dll']['sha256'])
        backup = Path(folder) / 'backup'
        shutil.copytree(profile, backup)
        third = run(new, profile, 'learn')
        checks['third-count'] = third['count'] == 3
        shutil.rmtree(profile)
        shutil.copytree(backup, profile)
        restored = run(old, profile, 'count')
        checks['backup-loses-later-learning'] = restored['count'] == 2
        checks['backup-is-not-lossless'] = restored['count'] != 3
        kept = run(new, profile, 'learn')
        reread = run(old, profile, 'count')
        checks['downgrade-keeps-new-word-state'] = kept['count'] == 3 and reread['count'] == 3
        blocked = run(new, profile, 'fail-before-word-commit')
        checks['failure-before-commit'] = blocked['saved'] == 0 and blocked['unchanged']
        retried = run(new, profile, 'retry')
        checks['retry-counts-once'] = retried['count'] == 4
        after = run(old, profile, 'fail-after-word-commit')
        visible = run(old, profile, 'count')
        checks['failure-after-word-commit-keeps-words'] = after['saved'] == 0 and visible['count'] >= after['count']
        compacted = run(new, profile, 'compact')
        checks['quarantine-created'] = 'words.quarantine-v1' in compacted['files']
        checks['redundant-created'] = 'learning-redundant-v1.tsv' in compacted['files']
        lab = profile / 'capacity'
        snap = Path(folder) / 'compact-backup'
        shutil.copytree(lab, snap)
        shutil.rmtree(lab)
        shutil.copytree(snap, lab)
        reopened = run(old, lab, 'count')
        checks['restored-metadata-reopens'] = 'words.quarantine-v1' in reopened['files'] and 'learning-redundant-v1.tsv' in reopened['files']
        forgotten = run(new, profile, 'forget')
        checks['delete-epoch-holds'] = forgotten['count'] == 0
        for label, build in [('old', old), ('new', new)]:
            for phase in ('before', 'after'):
                result = run(build, profile, 'same-session-' + phase)
                checks[label + '-same-session-retry-' + phase] = result['valid']
    report = {'checks': checks, 'old': str(old), 'new': str(new), 'limit': 'Same 1.1.14 snapshot format only. words.sync does not restore history weights. Backup rollback drops learning made after the backup.'}
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(checks, ensure_ascii=True, indent=2))
    raise SystemExit(0 if all(checks.values()) else 1)


if __name__ == '__main__':
    main()
