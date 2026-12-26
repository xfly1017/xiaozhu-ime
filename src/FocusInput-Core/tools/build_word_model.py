"""Convert the local libime reference ARPA to a bounded-vocabulary mobile model."""
from pathlib import Path
import argparse,hashlib,struct,collections,json
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--variants',action='store_true',help='write smaller independent test models too')
parser.add_argument('--large-variants',action='store_true',help='compare tens to about 100 MB without changing packaged resources')
args=parser.parse_args()
ROOT=Path(__file__).resolve().parents[1]
source=ROOT/'build/lm_sc.arpa'
assets=ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
vocab={'<unk>','<s>','</s>'}
for name in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']:
 for line in (assets/name).read_text(encoding='utf-8').split('...\n',1)[1].splitlines():
  if '\t' in line:vocab.add(line.split('\t')[0])
words=sorted(vocab); ids={word:i+1 for i,word in enumerate(words)}
records={};section=0;counts=collections.Counter()
with source.open(encoding='utf-8') as stream:
 for line in stream:
  if line.startswith('\\'):
   section=int(line[1]) if '-grams:' in line else 0
   continue
  fields=line.rstrip().split('\t')
  if not section or len(fields)<2:continue
  tokens=fields[1].split()
  if any(word not in ids for word in tokens):continue
  probability=float(fields[0]);backoff=float(fields[2]) if len(fields)>2 else 0.
  if section>1 and probability < (-5.0 if section==2 else -3.5):continue
  key=0
  for word in tokens:key=(key<<20)|ids[word]
  records[key]=(probability,backoff);counts[section]+=1
# Rank retained n-grams by joint mass, rather than conditional probability alone.
unigrams={key:value[0] for key,value in records.items() if key < (1<<20)}
def joint(item):
 key,(p,b)=item
 if key < (1<<40):return unigrams.get(key>>20,-10)+p
 history=key>>20
 return unigrams.get(key>>40,-10)+records.get(history,(-10,0))[0]+p
base={key:value for key,value in records.items() if key < (1<<20)}
ranked=[]
for lower,upper,budget in [(1<<20,1<<40,2500000 if args.large_variants else 750000),(1<<40,1<<60,1500000 if args.large_variants else 500000)]:
 pool=((key,value) for key,value in records.items() if lower<=key<upper)
 import heapq
 ranked.append(heapq.nlargest(budget,pool,key=joint))
configs=[('word-model.bin',750000,500000)]
if args.variants:configs += [('word-model-5mb.bin',100000,50000),('word-model-9mb.bin',250000,150000),('word-model-15mb.bin',500000,300000)]
if args.large_variants:configs += [('word-model-43mb.bin',1500000,1000000),('word-model-67mb.bin',2500000,1500000),('word-model-98mb.bin',-1,-1)]
manifest=[]
for name,bigrams,trigrams in configs:
 kept=dict(records) if bigrams==-1 else dict(base)
 if bigrams!=-1:
  kept.update(ranked[0][:bigrams]);kept.update(ranked[1][:trigrams])
 output=ROOT/'build'/name
 with output.open('wb') as stream:
  stream.write(b'FOCUS_WORD_LM_V1\n'+struct.pack('<II',len(words),len(kept)))
  for word in words:
   data=word.encode('utf-8');stream.write(struct.pack('<I',len(data))+data)
  for key,(p,b) in sorted(kept.items()):stream.write(struct.pack('<Qff',key,p,b))
 digest=hashlib.file_digest(output.open('rb'),'sha256').hexdigest()
 manifest.append({'file':name,'bytes':output.stat().st_size,'bigrams':bigrams,'trigrams':trigrams,'sha256':digest})
 print(name,'bytes',output.stat().st_size,'sha256',digest,flush=True)
(ROOT/'build'/('word-model-large-variants.json' if args.large_variants else 'word-model-variants.json')).write_text(json.dumps(manifest,indent=2),encoding='utf-8')
print('vocabulary',len(words),'source ngrams',dict(counts))
print('source_sha256',hashlib.file_digest(source.open('rb'),'sha256').hexdigest())
