"""Evaluate unpruned variants from the same ARPA source, capped below 200 MB."""
import collections,hashlib,json,struct,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];source=ROOT/'build/lm_sc.arpa'
assets=ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
expected='9cbfd115c139162fbafc54a1b7a2dbd03d16ac7cd1bb127b2bfbbbfc78436dfa'
if hashlib.file_digest(source.open('rb'),'sha256').hexdigest()!=expected:raise ValueError('unexpected ARPA source')
dictionary={'<unk>','<s>','</s>'}
for name in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']:
 for line in (assets/name).read_text(encoding='utf-8').split('...\n',1)[1].splitlines():
  if '\t' in line:dictionary.add(line.split('\t')[0])
all_words=set(dictionary);section=0
with source.open(encoding='utf-8') as stream:
 for line in stream:
  if line.startswith('\\2-grams:'):break
  if line.startswith('\\1-grams:'):section=1;continue
  fields=line.rstrip().split('\t')
  if section and len(fields)>=2:all_words.add(fields[1])
baseline=next(r for r in json.loads((ROOT/'build/word-model-large-variants.json').read_text(encoding='utf-8')) if r['file']=='word-model-43mb.bin')
manifest=[baseline]
for name,vocab in [('word-model-unpruned-vocab.bin',dictionary),('word-model-full.bin',all_words)]:
 words=sorted(vocab);ids={word:i+1 for i,word in enumerate(words)};records={};section=0;counts=collections.Counter()
 with source.open(encoding='utf-8') as stream:
  for line in stream:
   if line.startswith('\\'):
    section=int(line[1]) if '-grams:' in line else 0;continue
   fields=line.rstrip().split('\t')
   if not section or len(fields)<2:continue
   tokens=fields[1].split()
   if any(word not in ids for word in tokens):continue
   key=0
   for word in tokens:key=(key<<20)|ids[word]
   records[key]=(float(fields[0]),float(fields[2]) if len(fields)>2 else 0.);counts[section]+=1
 output=ROOT/'build'/name
 with output.open('wb') as stream:
  stream.write(b'FOCUS_WORD_LM_V1\n'+struct.pack('<II',len(words),len(records)))
  for word in words:
   data=word.encode('utf-8');stream.write(struct.pack('<I',len(data))+data)
  for key,(p,b) in sorted(records.items()):stream.write(struct.pack('<Qff',key,p,b))
 if output.stat().st_size>200000000:raise ValueError('model exceeds requested cap')
 manifest.append({'file':name,'bytes':output.stat().st_size,'vocabulary':len(words),'ngrams':dict(counts),
  'sha256':hashlib.file_digest(output.open('rb'),'sha256').hexdigest()})
 print(name,output.stat().st_size,'bytes',len(words),'words',dict(counts),flush=True)
 del records
for model in manifest:
 source_model=ROOT/'build'/model['file'];compressed=source_model.with_suffix('.test.zip')
 with zipfile.ZipFile(compressed,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as archive:archive.write(source_model,'word-model.bin')
 with zipfile.ZipFile(compressed) as archive:model['zip_entry_bytes']=archive.getinfo('word-model.bin').compress_size
 compressed.unlink()
 print('ZIP level 6',model['file'],model['zip_entry_bytes'],'bytes',flush=True)
(ROOT/'build/word-model-full-variants.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
