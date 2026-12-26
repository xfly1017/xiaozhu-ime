"""Paired synthetic error evaluation of unmodified libime correction profiles.

This measures expected-phrase recovery, not accuracy on real typing errors.
No learning, phrase overrides, custom mappings, or production installation.
"""
import argparse
import ctypes as C
import hashlib
import json
import os
import statistics
import time
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / 'build/mature-engine-baseline'
BUILD = BASE / 'native-libime-1.1.14'
OUT = BASE / 'correction-review'
SEEDS = ROOT / 'data/mature_quality_seeds_v1.json'


def cases():
    result = []
    for index, seed in enumerate(json.loads(SEEDS.read_text(encoding='utf-8'))):
        raw = seed['pinyin'].replace(' ', '')
        common = dict(seed=index, canonical=raw, expected=seed['expected'])
        result.append(dict(common, family='clean', raw=raw))
        mutations = defaultdict(set)
        for i, letter in enumerate(raw):
            mutations['deletion'].add(raw[:i] + raw[i+1:])
            mutations['duplication'].add(raw[:i] + letter + raw[i:])
            if i+1 < len(raw) and letter != raw[i+1]:
                mutations['transposition'].add(raw[:i] + raw[i+1] + letter + raw[i+2:])
            for row in ['qwertyuiop', 'asdfghjkl', 'zxcvbnm']:
                if letter not in row:
                    continue
                pos = row.index(letter)
                for neighbor in [pos-1, pos+1]:
                    if 0 <= neighbor < len(row):
                        mutations['neighbor'].add(raw[:i] + row[neighbor] + raw[i+1:])
        for family, values in sorted(mutations.items()):
            # Fixed sampling independent of decoder output; three per family/seed.
            chosen = sorted(values, key=lambda v: hashlib.sha256((family+v).encode()).hexdigest())[:3]
            result.extend(dict(common, family=family, raw=value) for value in chosen)
    return result


def main():
    global BUILD, OUT, SEEDS
    parser = argparse.ArgumentParser()
    parser.add_argument('--edit-graph', action='store_true')
    parser.add_argument('--seeds', type=Path)
    parser.add_argument('--output', type=Path)
    options = parser.parse_args()
    if options.edit_graph:
        BUILD = BASE/'native-edit-graph'
        OUT = BASE/'edit-graph-review'
    if options.seeds:
        SEEDS = options.seeds.resolve()
    if options.output:
        OUT = options.output.resolve()
    OUT.mkdir(exist_ok=True)
    search = [os.add_dll_directory(str(p)) for p in
              [BUILD, BUILD/'bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']]
    dll = C.CDLL(str(BUILD/'libmature_session_bridge.dll'))
    ptr, size, u64 = C.c_void_p, C.c_size_t, C.c_uint64
    signatures = {
        'create': ([C.c_char_p]*3, ptr), 'destroy': ([ptr], None),
        'clear': ([ptr], C.c_int), 'type': ([ptr, C.c_char_p], C.c_int),
        'set_correction': ([ptr, C.c_int], C.c_int),
        'generation': ([ptr], u64), 'count': ([ptr], size),
        'candidate_read': ([ptr, size, u64, C.POINTER(size), ptr, size], size),
        'select': ([ptr, size, u64], C.c_int), 'complete': ([ptr], C.c_int),
        'selected_length': ([ptr], size), 'backspace': ([ptr], C.c_int),
    }
    for name, (args, result) in signatures.items():
        f = getattr(dll, 'fm_'+name)
        f.argtypes, f.restype = args, result

    def candidates(session):
        generation = dll.fm_generation(session)
        result = []
        for i in range(min(5, dll.fm_count(session))):
            end = size()
            needed = dll.fm_candidate_read(session, i, generation, C.byref(end), None, 0)
            if not needed:
                raise RuntimeError('candidate size query failed')
            text = C.create_string_buffer(needed)
            if dll.fm_candidate_read(session, i, generation, C.byref(end), text, needed) != needed:
                raise RuntimeError('candidate read failed')
            result.append(dict(text=text.value.decode('utf-8'), end=end.value))
        return result

    corpus = cases()
    corpus_bytes = json.dumps(corpus, ensure_ascii=False, indent=2).encode('utf-8')
    (OUT/'cases.json').write_bytes(corpus_bytes)
    rows, summaries = [], {}
    for profile in ([0, 1, 2] if options.edit_graph else [0, 1]):
        session = dll.fm_create(str(BASE/'native-data/sc.dict').encode(),
                                str(BASE/'native-data/zh_CN.lm').encode(), None)
        if not session:
            raise RuntimeError('engine creation failed')
        try:
            if not dll.fm_set_correction(session, profile):
                raise RuntimeError('correction configuration failed')
            for number, case in enumerate(corpus):
                if not dll.fm_clear(session):
                    raise RuntimeError('clear failed')
                start = time.perf_counter()
                if not dll.fm_type(session, case['raw'].encode('ascii')):
                    raise RuntimeError('input failed')
                pool = candidates(session)
                elapsed = (time.perf_counter()-start)*1000
                matches = [i for i, c in enumerate(pool)
                           if c['text'] in case['expected'] and c['end'] == len(case['raw'])]
                row = dict(case, profile=profile, candidates=pool, top1=0 in matches,
                           top5=bool(matches), ms=elapsed)
                if matches:
                    selected = dll.fm_select(session, matches[0], dll.fm_generation(session))
                    row['select_consumes_all'] = bool(selected and dll.fm_complete(session)
                                                     and dll.fm_selected_length(session) == len(case['raw']))
                    row['undo_selection'] = bool(dll.fm_backspace(session)
                                                  and dll.fm_selected_length(session) == 0)
                if case['family'] == 'clean':
                    dll.fm_clear(session)
                    for letter in case['raw']:
                        if not dll.fm_type(session, letter.encode('ascii')):
                            raise RuntimeError('incremental input failed')
                        candidates(session)
                    row['incremental_matches_batch'] = candidates(session) == pool
                rows.append(row)
                if number % 50 == 0:
                    print('PROFILE', profile, 'CASE', number, '/', len(corpus), flush=True)
        finally:
            dll.fm_destroy(session)
        groups = {}
        for family in ['clean', 'neighbor', 'transposition', 'deletion', 'duplication']:
            subset = [r for r in rows if r['profile'] == profile and r['family'] == family]
            groups[family] = dict(total=len(subset), top1=sum(r['top1'] for r in subset),
                                  top5=sum(r['top5'] for r in subset),
                                  p50_ms=statistics.median(r['ms'] for r in subset))
        summaries[str(profile)] = groups
        print('SUMMARY', profile, json.dumps(groups), flush=True)
    paired = []
    for profile in ([1, 2] if options.edit_graph else [1]):
        for base, other in zip(rows[:len(corpus)], rows[profile*len(corpus):(profile+1)*len(corpus)]):
            if base['top1'] != other['top1'] or base['top5'] != other['top5']:
                paired.append(dict(case=base['raw'], family=base['family'], profile=profile,
                                   default=base['candidates'], other=other['candidates'],
                                   top1_change=int(other['top1'])-int(base['top1']),
                                   top5_change=int(other['top5'])-int(base['top5'])))
    contracts = {name: all(r.get(name, True) for r in rows) for name in
                 ['select_consumes_all', 'undo_selection', 'incremental_matches_batch']}
    result = dict(seed_sha256=hashlib.sha256(SEEDS.read_bytes()).hexdigest(),
                  corpus_sha256=hashlib.sha256(corpus_bytes).hexdigest(),
                  seed_path=str(SEEDS),
                  scope='synthetic recovery benchmark; not real-world accuracy or independent holdout',
                  summaries=summaries, contracts=contracts, paired_changes=paired, rows=rows)
    (OUT/'results.json').write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    print('CONTRACTS', json.dumps(contracts), flush=True)
    return not all(contracts.values())


if __name__ == '__main__':
    raise SystemExit(main())
