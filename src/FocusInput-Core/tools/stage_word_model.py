"""Stage the selected evaluated binary to both client source resource directories."""
import hashlib,json,shutil
from pathlib import Path
root=Path(__file__).resolve().parents[1]
manifest=json.loads((root/'build/word-model-large-variants.json').read_text(encoding='utf-8'))
selected=next(row for row in manifest if row['file']=='word-model-43mb.bin')
source=root/'build'/selected['file']
if hashlib.file_digest(source.open('rb'),'sha256').hexdigest()!=selected['sha256']:raise ValueError('model digest mismatch')
for directory in [root.parent/'Zhu-IME/app/src/main/assets/ime',root.parent/'FocusInput-Windows/resources/dictionary']:
 target=directory/'word-model.bin';shutil.copyfile(source,target)
 print('staged',target,target.stat().st_size,selected['sha256'])
