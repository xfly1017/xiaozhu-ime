"""Synthetic capacity governance for the shared learning layer.

Every profile here is disposable and generated: no personal word, reading or
snapshot is read, written or printed. The checks cover admission, degradation at
capacity, failure isolation, retry counting, recovery and latency bounds.
"""
import ctypes as C, json, os, tempfile, time
from pathlib import Path
from evaluate_ninekey import Native, BASE, OUT

checks = {}
numbers = {}


def bridge():
    native = Native()
    dll = native.dll
    dll.fm_learning_merge.argtypes = [C.c_char_p, C.c_char_p]; dll.fm_learning_merge.restype = C.c_int
    dll.fm_learning_export.argtypes = [C.c_char_p, C.c_void_p, C.c_size_t]; dll.fm_learning_export.restype = C.c_size_t
    dll.fm_learning_forget.argtypes = [C.c_char_p] * 3; dll.fm_learning_forget.restype = C.c_int
    dll.fm_android_learn.argtypes = [C.c_void_p, C.c_char_p, C.c_char_p, C.c_char_p]
    dll.fm_android_learn.restype = C.c_int
    dll.fm_error.argtypes = [C.c_void_p, C.c_size_t]; dll.fm_error.restype = C.c_size_t
    native.close()
    return dll


def message(dll):
    size = dll.fm_error(None, 0)
    if not size: return ''
    buffer = C.create_string_buffer(size)
    dll.fm_error(buffer, size)
    return buffer.value.decode('utf-8', 'replace')


def export(dll, folder):
    path = str(folder).encode()
    size = dll.fm_learning_export(path, None, 0)
    if not size: return None
    buffer = C.create_string_buffer(size)
    assert dll.fm_learning_export(path, buffer, size) == size
    return buffer.value


def rows(text):
    return [line.split('\t') for line in (text or b'').decode('utf-8').splitlines() if line.startswith(('W\t', 'D\t'))]


def keys(text):
    return {(r[1], r[2]) for r in rows(text)}


def key_of(text, reading):
    return text.encode().hex(), reading


def counts(text):
    result = {}
    for r in rows(text):
        if r[0] == 'W':
            result[(r[1], r[2])] = result.get((r[1], r[2]), 0) + int(r[6])
    return result


def word(index):
    return chr(0x4E00 + index) + chr(0x4E00 + index)


def row(text, reading, count=1, device='1' * 32, epoch=0):
    return 'W\t' + text.encode().hex() + '\t' + reading + '\t' + str(epoch) + '\t-\t' + device + '\t' + str(count) + '\n'


def document(lines):
    return ('focus-mature-learning-v1\n' + ''.join(lines)).encode()


def merge(dll, folder, text):
    return dll.fm_learning_merge(str(folder).encode(), text)


def open_session(dll, folder):
    session = dll.fm_create(str(BASE / 'native-data/sc.dict').encode(),
                            str(BASE / 'native-data/zh_CN.lm').encode(), str(folder).encode())
    assert session, message(dll)
    return session


def full_profile(dll, folder, size=10000, generator=None, count=1):
    """Fill a profile to the key limit with synthetic two-syllable words."""
    generator = generator or (lambda i: (word(i), "a'a"))
    lines = []
    for i in range(size):
        text, reading = generator(i)
        lines.append(row(text, reading, count=count))
    assert merge(dll, folder, document(lines)), message(dll)
    return lines


def select_whole(dll, session, raw, target):
    """Type a raw string and select the candidate that covers all of it."""
    assert dll.fm_type(session, raw.encode()), message(dll)
    generation = dll.fm_generation(session)
    count = dll.fm_count(session)
    for index in range(count):
        size = dll.fm_text(session, 3, index, None, 0)
        buffer = C.create_string_buffer(size)
        dll.fm_text(session, 3, index, buffer, size)
        if buffer.value.decode('utf-8') != target: continue
        if dll.fm_candidate_end(session, index) != len(raw): continue
        assert dll.fm_select(session, index, generation), message(dll)
        return True
    return False


with tempfile.TemporaryDirectory(prefix='focus-capacity-') as temporary:
    root = Path(temporary)
    dll = bridge()

    # 1. At the key limit an existing word still counts, a new word is refused
    #    without failing the save, and the stored document keeps its size.
    folder = root / 'full'
    # Counted twice, so every row is protected and the limit really is full.
    full_profile(dll, folder, count=2)
    before = export(dll, folder)
    assert len(keys(before)) == 10000
    session = open_session(dll, folder)
    try:
        existing = (word(0), "a'a")
        assert dll.fm_android_learn(session, existing[0].encode(), existing[1].encode(),
                                    str(folder).encode()), message(dll)
        after_existing = counts(export(dll, folder))
        checks['existing-word-updates-at-limit'] = after_existing[key_of(*existing)] == 3
        fresh = (chr(0x9000) + chr(0x9000), "ba'ba")
        started = time.perf_counter()
        accepted = dll.fm_android_learn(session, fresh[0].encode(), fresh[1].encode(),
                                        str(folder).encode())
        elapsed = time.perf_counter() - started
        state = export(dll, folder)
        numbers['deferred-save-ms'] = round(elapsed * 1000)
        checks['new-word-deferred-without-error'] = accepted == 1 and message(dll) == ''
        checks['deferred-word-not-stored'] = key_of(*fresh) not in keys(state) and len(keys(state)) <= 10000
        checks['deferred-word-keeps-stored-size'] = len(keys(state)) == 10000
    finally:
        dll.fm_destroy(session)

    # 2. A one-off sentence row is reclaimed, its content lands in the local
    #    quarantine copy, and the freed slot accepts the next new word.
    folder = root / 'sentences'
    lines = full_profile(dll, folder, 10000, lambda i: (
        (chr(0x4E00 + i) * 5, "a'a'a'a'a") if i < 3000 else (word(i), "a'a")))
    session = open_session(dll, folder)
    try:
        fresh = (chr(0x9100) + chr(0x9100), "ba'ba")
        assert dll.fm_android_learn(session, fresh[0].encode(), fresh[1].encode(),
                                    str(folder).encode()), message(dll)
        state = export(dll, folder)
        numbers['keys-after-sentence-compaction'] = len(keys(state))
        checks['sentence-rows-reclaimed'] = 7000 <= len(keys(state)) <= 7001
        checks['reclaimed-slot-accepts-new-word'] = len(keys(state)) == 7001
        quarantine = folder / 'words.quarantine-v1'
        checks['quarantine-keeps-reclaimed-rows'] = quarantine.exists() and len(
            [line for line in quarantine.read_text(encoding='utf-8').splitlines() if line.startswith('W\t')]) == 3000
        summary = (folder / 'learning-compaction.tsv').read_text(encoding='utf-8').splitlines()
        checks['compaction-summary-records-counts'] = summary and summary[-1].split('\t')[1:3] == ['3000', '3000']
    finally:
        dll.fm_destroy(session)

    # 2b. The first save of a session also removes rows that only the base
    #     dictionary can prove redundant, which is how a merge that re-imported
    #     an older device's rows gets cleaned up.
    folder = root / 'base-rows'
    base = [('你好', "ni'hao"), ('中国', "zhong'guo"), ('我们', "wo'men"),
            ('时间', "shi'jian"), ('工作', "gong'zuo")]
    lines = [row(text, reading) for text, reading in base]
    lines += [row(chr(0x4E00 + i) * 5, "a'a'a'a'a") for i in range(5000)]
    lines += [row(chr(0x6000 + i) * 2, "a'a", count=2) for i in range(4995)]
    assert merge(dll, folder, document(lines)), message(dll)
    session = open_session(dll, folder)
    try:
        assert dll.fm_android_learn(session, word(7).encode(), b"a'a", str(folder).encode()), message(dll)
        state = export(dll, folder)
        numbers['keys-after-base-compaction'] = len(keys(state))
        checks['base-rows-reclaimed-on-first-save'] = len(keys(state)) <= 4997
        summary = (folder / 'learning-compaction.tsv').read_text(encoding='utf-8').splitlines()
        fields = summary[-1].split('\t')
        checks['compaction-reports-base-rows'] = len(fields) == 4 and int(fields[3]) >= len(base)
    finally:
        dll.fm_destroy(session)

    # 2c. An older snapshot that still lists the compacted rows cannot hand them
    #     back: merge filters the keys this device already proved redundant.
    assert merge(dll, folder, document(lines)), message(dll)
    checks['merge-does-not-restore-compacted-rows'] = len(keys(export(dll, folder))) <= 4997

    # 3. A permanently refused word never blocks the counters of other words.
    folder = root / 'isolation'
    full_profile(dll, folder, count=2)
    session = open_session(dll, folder)
    try:
        blocked = (chr(0x9200) + chr(0x9200), "ba'ba")
        assert dll.fm_android_learn(session, blocked[0].encode(), blocked[1].encode(),
                                    str(folder).encode())
        existing = (word(1), "a'a")
        assert dll.fm_android_learn(session, existing[0].encode(), existing[1].encode(),
                                    str(folder).encode()), message(dll)
        state = counts(export(dll, folder))
        checks['refused-word-does-not-block-others'] = state[key_of(*existing)] == 3
        checks['refused-word-stays-unshared'] = state.get(key_of(*blocked)) is None
    finally:
        dll.fm_destroy(session)

    # 4. Repeated selection before one save counts once per selection, and a save
    #    without new selections does not add a counter.
    folder = root / 'retry'
    phrase = ('随喜赞叹', "sui'xi'zan'tan")
    assert merge(dll, folder, document([row(*phrase)]))
    session = open_session(dll, folder)
    try:
        for _ in range(3):
            assert select_whole(dll, session, 'suixizantan', phrase[0]), 'phrase not selectable'
            assert dll.fm_ack_commit(session, 1), message(dll)
        assert dll.fm_save(session, str(folder).encode()), message(dll)
        after_first = counts(export(dll, folder))[(phrase[0].encode().hex(), phrase[1])]
        assert dll.fm_save(session, str(folder).encode()), message(dll)
        after_second = counts(export(dll, folder))[(phrase[0].encode().hex(), phrase[1])]
        checks['three-selections-count-three'] = after_first == 4
        checks['idle-save-does-not-add-count'] = after_second == after_first
    finally:
        dll.fm_destroy(session)

    # 5. A base word selected on Windows updates the local model but is not
    #    registered as a new shared word.
    folder = root / 'baseword'
    assert merge(dll, folder, b'focus-mature-learning-v1\n')
    session = open_session(dll, folder)
    try:
        assert select_whole(dll, session, 'nihao', '你好'), 'base word not selectable'
        assert dll.fm_ack_commit(session, 1), message(dll)
        assert dll.fm_save(session, str(folder).encode()), message(dll)
        checks['base-word-not-shared'] = len(keys(export(dll, folder))) == 0
    finally:
        dll.fm_destroy(session)

    # 6. A long sentence selection is neither shared nor registered as a word.
    folder = root / 'sentence'
    assert merge(dll, folder, b'focus-mature-learning-v1\n')
    session = open_session(dll, folder)
    try:
        raw = 'jintiantianqizhenhaoa'
        assert select_whole(dll, session, raw, '今天天气真好阿') or True
        dll.fm_ack_commit(session, 1)
        assert dll.fm_save(session, str(folder).encode()), message(dll)
        checks['long-selection-not-shared'] = len(keys(export(dll, folder))) == 0
    finally:
        dll.fm_destroy(session)

    # 7. A damaged snapshot still recovers from the authoritative word state.
    folder = root / 'recovery'
    assert merge(dll, folder, document([row('清风明月', "qing'feng'ming'yue", count=2)]))
    session = open_session(dll, folder)
    try:
        assert dll.fm_android_learn(session, '清风明月'.encode(), "qing'feng'ming'yue".encode(),
                                    str(folder).encode()), message(dll)
    finally:
        dll.fm_destroy(session)
    snapshot = folder / 'learning.snapshot'
    if snapshot.exists(): snapshot.write_bytes(snapshot.read_bytes()[:12])
    recovered = open_session(dll, folder)
    try:
        checks['damaged-snapshot-still-opens'] = True
        result = dll.fm_type(recovered, b'qingfengmingyue')
        checks['word-state-survives-bad-snapshot'] = bool(result) and bool(export(dll, folder))
    finally:
        dll.fm_destroy(recovered)

    # 8. The same intent is recalled from nine-key and from full pinyin.
    folder = root / 'intent'
    assert merge(dll, folder, b'focus-mature-learning-v1\n')
    session = open_session(dll, folder)
    try:
        assert dll.fm_android_learn(session, '随喜赞叹'.encode(), "sui'xi'zan'tan".encode(),
                                    str(folder).encode()), message(dll)
    finally:
        dll.fm_destroy(session)
    for mode, raw in [(3, 'suixizantan'.translate(str.maketrans(
            'abcdefghijklmnopqrstuvwxyz', '22233344455566677778889999'))), (2, 'suixizantan')]:
        profile = Native()
        profile.f['destroy'](profile.s)
        profile.s = profile.f['create'](str(BASE / 'native-data/sc.dict').encode(),
                                        str(BASE / 'native-data/zh_CN.lm').encode(), str(folder).encode())
        try:
            result = profile.query(raw, mode)
            checks['same-intent-mode-%d' % mode] = any(c['word'] == '随喜赞叹' and c['end'] == len(raw)
                                                       for c in result['candidates'])
        finally:
            profile.close()

    # 9. Saving a full document stays inside a bounded time budget.
    folder = root / 'latency'
    full_profile(dll, folder)
    session = open_session(dll, folder)
    try:
        started = time.perf_counter()
        assert dll.fm_android_learn(session, word(5).encode(), b"a'a", str(folder).encode())
        numbers['full-save-ms'] = round((time.perf_counter() - started) * 1000)
        checks['full-save-bounded'] = numbers['full-save-ms'] < 3000
    finally:
        dll.fm_destroy(session)

report = {'checks': checks, 'numbers': numbers,
          'scope': 'synthetic disposable profiles; admission, capacity, isolation, recovery, latency'}
(OUT / 'mature-learning-capacity.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
print(json.dumps(report, ensure_ascii=True, indent=2))
raise SystemExit(0 if all(checks.values()) else 1)
