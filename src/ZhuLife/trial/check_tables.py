"""Compare Rime 4.0 tables, allowing only checksum and tied-entry order."""
from pathlib import Path
from struct import unpack_from
from zipfile import ZipFile
import os
from hashlib import sha256

def compare(pc, phone):
    a = bytearray(pc)
    b = phone
    if not a.startswith(b'Rime::Table/4.0\0') or a[:32] != b[:32] or a[36:68] != b[36:68]:
        raise ValueError('Rime header mismatch')
    a[32:36] = b[32:36]
    def number(pos):
        return unpack_from('<I', a, pos)[0]
    def target(pos):
        return pos + unpack_from('<i', a, pos)[0]
    def walk(pos, depth):
        changed = 0
        for i in range(number(pos)):
            node = pos + 4 + i * (12 if depth == 1 else 16)
            entry = node + (0 if depth == 1 else 4)
            count = number(entry)
            if count > 1:
                start = target(entry+4)
                end = start + 8*count
                if a[start:end] != b[start:end]:
                    def records(data):
                        return [data[j:j+8] for j in range(start,end,8)]
                    x,y = records(a),records(b)
                    if sorted(x) != sorted(y) or [r[4:] for r in x] != [r[4:] for r in y]:
                        raise ValueError(f'entry or weight mismatch at {start}')
                    a[start:end] = b[start:end]
                    changed += 1
            if depth < 3 and number(entry+8):
                changed += walk(target(entry+8),depth+1)
            elif depth == 3 and number(entry+8):
                pos4 = target(entry+8)
                size = number(pos4)
                def long_records(data):
                    end = pos4+4+16*size
                    rows = []
                    for j in range(pos4+4,end,16):
                        length, rel = unpack_from('<Ii', data,j)
                        if j+4+rel != end:
                            raise ValueError('unexpected tail layout')
                        rows.append((data[j+8:j+16],data[end:end+4*length]))
                        end += 4*length
                    return rows,end
                x,end = long_records(a)
                if a[pos4:end] != b[pos4:end]:
                    y,other = long_records(b)
                    if end != other or sorted(x)!=sorted(y) or [r[0][4:] for r in x]!=[r[0][4:] for r in y]:
                        raise ValueError(f'long entry mismatch at {pos4}')
                    a[pos4:end] = b[pos4:end]
                    changed += 1
        return changed
    groups = walk(target(48),1) if a != b else 0
    if a != b:
        raise ValueError(f'unmatched bytes at {next((i for i,(x,y) in enumerate(zip(a,b)) if x!=y),len(a))}')
    print(number(40), 'entries;', groups, 'reordered groups')

if __name__ == '__main__':
    root = Path(__file__).resolve().parents[3]
    art = root/'src/ZhuLife/.artifacts'
    for name in ('rime_ice.table.bin','melt_eng.table.bin'):
        print(name)
        compare((Path(os.environ['APPDATA'])/'Rime/build'/name).read_bytes(),
                (art/'droid9/assets/dict'/name).read_bytes())
    stage,apk='rime-candidate','FocusIME-1.0.6-rc1-arm64.apk'
    package = Path(os.environ.get('XIAOZHU_APK_OUTPUT',root/'distribution'))/apk
    build = art/stage/'app/build/outputs/apk/release/app-release.apk'
    if sha256(package.read_bytes()).digest() != sha256(build.read_bytes()).digest():
        raise ValueError(apk)
    with ZipFile(package) as z:
        for path in (art/'droid9/assets/dict').glob('*.table.bin'):
            if z.read('assets/dict/'+path.name) != path.read_bytes():
                raise ValueError(path.name)
    print(apk, 'OK')
