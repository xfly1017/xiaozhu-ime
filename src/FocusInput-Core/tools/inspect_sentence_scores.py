"""Offline probability diagnostics; never reads personal learning files."""
import struct
from pathlib import Path
p = Path(__file__).resolve().parents[2] / 'Zhu-IME/app/src/main/assets/ime/word-model.bin'
with p.open('rb') as f:
    assert f.readline() == b'FOCUS_WORD_LM_V1\n'
    words, count = struct.unpack('<II', f.read(8))
    ids = {}
    for i in range(1, words + 1):
        length, = struct.unpack('<I', f.read(4))
        ids[f.read(length).decode('utf-8')] = i
    records = {key: (prob, backoff) for key, prob, backoff in struct.iter_unpack('<Qff', f.read())}
def score(a, b, word):
    a, b, word = ids.get(a, 0), ids.get(b, 0), ids.get(word, ids.get('<unk>', 0))
    backoff = 0
    if a and b:
        if (a << 40 | b << 20 | word) in records:
            return records[a << 40 | b << 20 | word][0], 'trigram'
        backoff += records.get(a << 20 | b, (0, 0))[1]
    if b:
        if (b << 20 | word) in records:
            return backoff + records[b << 20 | word][0], 'bigram'
        backoff += records.get(b, (0, 0))[1]
    return backoff + records.get(word, (-10, 0))[0], 'unigram'
for first in ('一', '以', '已'):
    for tokens in ((first, '处理'), (first, '处理', '结果', '为准')):
        history = ['', '<s>']
        values = []
        for word in tokens + ('</s>',):
            value, order = score(*history, word)
            values.append((word, round(value, 3), order))
            history = [history[-1], word]
        print(''.join(tokens), values, 'total=', round(sum(v[1] for v in values), 3))
