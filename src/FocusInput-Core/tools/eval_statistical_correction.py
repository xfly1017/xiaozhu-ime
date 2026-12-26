"""Isolate transposition search from neural reranking using the same compact LM.

This offline arm scores the shared candidate pool with word n-gram probabilities,
plus a fixed -1.5 log10 one-edit prior. It is not installed in the product.
"""
import bisect,functools,json,math,struct,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];OUT=ROOT/'build/model-evaluation'
data=(ROOT/'build/word-model.bin').read_bytes();offset=len(b'FOCUS_WORD_LM_V1\n')
word_count,record_count=struct.unpack_from('<II',data,offset);offset+=8
ids={}
for i in range(1,word_count+1):
 size=struct.unpack_from('<I',data,offset)[0];offset+=4
 ids[data[offset:offset+size].decode('utf-8')]=i;offset+=size
records_offset=offset
@functools.lru_cache(maxsize=200000)
def find(key):
 low,high=0,record_count
 while low<high:
  middle=(low+high)//2
  found=struct.unpack_from('<Q',data,records_offset+middle*16)[0]
  if found<key:low=middle+1
  else:high=middle
 if low<record_count and struct.unpack_from('<Q',data,records_offset+low*16)[0]==key:
  return struct.unpack_from('<ff',data,records_offset+low*16+8)
 return None
def probability(a,b,w):
 if not w:w=ids['<unk>']
 backoff=0.
 if a and b:
  direct=find((a<<40)|(b<<20)|w)
  if direct:return direct[0]
  history=find((a<<20)|b)
  if history:backoff+=history[1]
 if b:
  direct=find((b<<20)|w)
  if direct:return backoff+direct[0]
  history=find(b)
  if history:backoff+=history[1]
 unigram=find(w)
 return backoff+(unigram[0] if unigram else -10.)
def score(text,context):
 history=[];end=len(context)
 while end and len(history)<2:
  match=None
  for start in range(max(0,end-32),end):
   word=context[start:end]
   if word in ids:match=start;history.append(ids[word]);break
  if match is None:break
  end=match
 previous=history[0] if history else ids['<s>'];previous2=history[1] if len(history)>1 else 0
 paths=[{} for _ in range(len(text)+1)];paths[0][(previous2,previous)]=0.
 for start in range(len(text)):
  best=sorted(paths[start].items(),key=lambda x:x[1],reverse=True)[:32]
  for end in range(start+1,len(text)+1):
   word=text[start:end]
   if word not in ids:continue
   w=ids[word]
   for (a,b),before in best:
    value=before+probability(a,b,w)
    paths[end][(b,w)]=max(paths[end].get((b,w),-math.inf),value)
 return max(paths[-1].values(),default=-math.inf)
rows=json.loads((OUT/'prepared-all-swaps.json').read_text(encoding='utf-8'));results=[]
for row in rows:
 start=time.perf_counter();scores=[]
 for word in row['correction_pool']:
  value=score(word,row['context']);edits=0 if word in row['raw_pool'] else 1
  scores.append((value-1.5*edits,word,value,edits))
 scores.sort(reverse=True)
 selected=scores[0][1] if scores else row['statistical']
 selected_no_prior=max(scores,key=lambda item:item[2])[1] if scores else row['statistical']
 results.append({'id':row['id'],'selected':selected,'selected_no_prior':selected_no_prior,'scores':scores,'score_python_ms':(time.perf_counter()-start)*1000})
(OUT/'statistical-correction.json').write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding='utf-8')
print('statistical correction',sum(result['selected'] in row['expected'] for result,row in zip(results,rows)),'/',len(rows))
print('same pool, no edit prior',sum(result['selected_no_prior'] in row['expected'] for result,row in zip(results,rows)),'/',len(rows))
for result,row in zip(results,rows):
 if result['selected']!=row['statistical']:print(row['id'],row['statistical'],'->',result['selected'])
