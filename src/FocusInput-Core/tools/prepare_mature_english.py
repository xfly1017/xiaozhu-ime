"""Fetch the unmodified English frequency list used by Fcitx spell builds."""
import hashlib
import io
import json
import tarfile
import urllib.request
from pathlib import Path

BASE = Path(__file__).resolve().parents[1]/'build/mature-engine-baseline'
URL = 'https://download.fcitx-im.org/data/en_dict-20121020.tar.gz'
EXPECTED = 'c44a5d7847925eea9e4d2d04748d442cd28dd9299a0b572ef7d91eac4f5a6ceb'


def main():
    archive = BASE/'en_dict-20121020.tar.gz'
    data = archive.read_bytes() if archive.exists() else urllib.request.urlopen(URL, timeout=30).read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != EXPECTED:
        raise ValueError('Fcitx English asset SHA256 mismatch')
    with tarfile.open(fileobj=io.BytesIO(data)) as source:
        entry = next(m for m in source.getmembers() if m.name == 'en_dict.txt' and m.isfile())
        text = source.extractfile(entry).read()
    destination = BASE/'native-data/en_dict.txt'
    destination.parent.mkdir(parents=True, exist_ok=True)
    archive.write_bytes(data)
    destination.write_bytes(text)
    manifest = dict(url=URL, sha256=digest, bytes=len(data), text_sha256=hashlib.sha256(text).hexdigest())
    (BASE/'english-asset-manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    print('VERIFIED', digest, 'TEXT_BYTES', len(text))


if __name__ == '__main__':
    main()
