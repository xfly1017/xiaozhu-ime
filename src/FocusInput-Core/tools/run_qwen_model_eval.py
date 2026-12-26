"""Offline, fixed-case comparison of statistical decoding, Base-model generation,
and constrained candidate reranking. This script does not modify an installed IME.
"""
import json,os,time,statistics,hashlib,ctypes,sys
from pathlib import Path
import torch
from transformers import AutoTokenizer,AutoModelForCausalLM,StoppingCriteria,StoppingCriteriaList

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'build/model-evaluation';MODEL=ROOT/'build/qwen3-0.6b-base'
ALL_SWAPS='--all-swaps' in sys.argv
ROWS=json.loads((OUT/('prepared-all-swaps.json' if ALL_SWAPS else 'prepared.json')).read_text(encoding='utf-8'))
original={r['id']:r for r in [json.loads(line) for line in (OUT/'qwen-results.jsonl').read_text(encoding='utf-8').splitlines()]} if ALL_SWAPS else {}
torch.set_num_threads(min(8,os.cpu_count() or 1));torch.manual_seed(0)
device='cuda' if torch.cuda.is_available() else 'cpu';start=time.perf_counter()
tokenizer=AutoTokenizer.from_pretrained(MODEL,local_files_only=True)
tokenizer.pad_token=tokenizer.eos_token
model=AutoModelForCausalLM.from_pretrained(MODEL,local_files_only=True,
 torch_dtype=torch.float16 if device=='cuda' else torch.float32,attn_implementation='sdpa').to(device).eval()
if device=='cuda':torch.cuda.synchronize()
load_ms=(time.perf_counter()-start)*1000
print('loaded',torch.cuda.get_device_name() if device=='cuda' else 'CPU, 8 threads maximum',round(load_ms),'ms',flush=True)

class StopLine(StoppingCriteria):
 def __init__(self,start):self.start=start
 def __call__(self,input_ids,scores,**kwargs):
  return '\n' in tokenizer.decode(input_ids[0,self.start:],skip_special_tokens=True)

DEMOS=(
 '将中文拼音转换为汉字，只输出对应的后续文字，不重复上文。根据上文判断同音词。允许少量字母误触。\n'
 '上文：\n拼音：woxiangshuijiao\n汉字：我想睡觉\n'
 '上文：晚饭我想吃\n拼音：miantiao\n汉字：面条\n'
 '上文：\n拼音：qingdengyideng\n汉字：请等一等\n'
 '上文：\n拼音：shuru\n汉字：输入\n'
 '上文：\n拼音：shruu\n汉字：输入\n'
 '上文：运动员正在\n拼音：paobu\n汉字：跑步\n')
def sync():
 if device=='cuda':torch.cuda.synchronize()
def generate(row):
 prompt=DEMOS+f"上文：{row['context']}\n拼音：{row['code']}\n汉字："
 encoded=tokenizer(prompt,return_tensors='pt').to(device);size=encoded.input_ids.shape[1]
 sync();start=time.perf_counter()
 with torch.inference_mode():
  output=model.generate(**encoded,max_new_tokens=32,do_sample=False,
   temperature=None,top_p=None,top_k=None,pad_token_id=tokenizer.pad_token_id,
   stopping_criteria=StoppingCriteriaList([StopLine(size)]))
 sync();elapsed=(time.perf_counter()-start)*1000
 text=tokenizer.decode(output[0,size:],skip_special_tokens=True).split('\n')[0].strip()
 return text,elapsed,int(output.shape[1]-size)

def rank(row,pool):
 if not pool:return '',0.,[],''
 prefix=tokenizer.encode(row['context'],add_special_tokens=False) or [tokenizer.eos_token_id]
 sequences=[prefix+tokenizer.encode(word,add_special_tokens=False) for word in pool]
 sums=[];means=[];sync();start=time.perf_counter()
 for offset in range(0,len(pool),12):
  batch=sequences[offset:offset+12];width=max(map(len,batch))
  ids=torch.tensor([seq+[tokenizer.pad_token_id]*(width-len(seq)) for seq in batch],device=device)
  mask=torch.tensor([[1]*len(seq)+[0]*(width-len(seq)) for seq in batch],device=device)
  with torch.inference_mode():
   logits=model(input_ids=ids,attention_mask=mask,use_cache=False).logits[:,:-1].float()
   logp=logits.log_softmax(-1).gather(-1,ids[:,1:,None]).squeeze(-1)
   for i,seq in enumerate(batch):
    relevant=logp[i,len(prefix)-1:len(seq)-1]
    sums.append(float(relevant.sum()));means.append(float(relevant.mean()))
  del logits,logp,ids,mask
 sync();elapsed=(time.perf_counter()-start)*1000
 order=sorted(range(len(pool)),key=lambda i:sums[i],reverse=True)
 return pool[order[0]],elapsed,[{'word':pool[i],'log_probability':round(sums[i],5),'mean':round(means[i],5)} for i in order],pool[max(range(len(pool)),key=lambda i:means[i])]

# Initialize CUDA kernels/cache before reporting warm inference latency.
generate({'context':'晚饭我想吃','code':'miantiao'})
rank({'context':'晚饭我想吃'},['面条','棉条'])
if device=='cuda':torch.cuda.reset_peak_memory_stats()
metadata={'model_revision':json.loads((MODEL/'download-manifest.json').read_text(encoding='utf-8'))['sha'],
 'dataset_sha256':hashlib.sha256((ROOT/'data/model_eval_cases.json').read_bytes()).hexdigest(),
 'torch':torch.__version__,'device':device,'gpu':torch.cuda.get_device_name() if device=='cuda' else None,
 'dtype':'float16' if device=='cuda' else 'float32','threads':torch.get_num_threads(),'model_load_ms':load_ms,
 'model_disk_bytes':sum(p.stat().st_size for p in MODEL.iterdir() if p.is_file()),
 'standalone':'fixed six-example prompt, greedy generation, not fine-tuned',
 'rerank':'conditional candidate token log-probability sum; first ten probe candidates; no gold injection',
 'correction':'raw code plus every single adjacent transposition, no product decoder change',
 'all_inputs_transposition_search':ALL_SWAPS}
metadata_path=OUT/('metadata-all-swaps.json' if ALL_SWAPS else 'metadata.json')
metadata_path.write_text(json.dumps(metadata,ensure_ascii=False,indent=2),encoding='utf-8')
results=[]
with (OUT/('qwen-results-all-swaps.jsonl' if ALL_SWAPS else 'qwen-results.jsonl')).open('w',encoding='utf-8') as stream:
 for row in ROWS:
  if ALL_SWAPS:
   previous=original[row['id']]
   generated,gen_ms,tokens=previous['qwen'],previous['qwen_ms'],previous['generated_tokens']
   hybrid,hybrid_ms,scores,hybrid_mean=previous['hybrid'],previous['hybrid_ms'],previous['rank_scores'],previous['hybrid_mean']
  else:
   generated,gen_ms,tokens=generate(row)
   hybrid,hybrid_ms,scores,hybrid_mean=rank(row,row['raw_pool'])
  if ALL_SWAPS or row['group']=='typo':corrected,corr_ms,corr_scores,corr_mean=rank(row,row['correction_pool'])
  else:corrected,corr_ms,corr_scores,corr_mean=hybrid,hybrid_ms,scores,hybrid_mean
  result={**row,'qwen':generated,'qwen_ms':gen_ms,'generated_tokens':tokens,
   'hybrid':hybrid,'hybrid_ms':hybrid_ms,'hybrid_mean':hybrid_mean,'rank_scores':scores,
   'corrected_hybrid':corrected,'corrected_hybrid_ms':corr_ms+row['correction_search_ms'],
   'corrected_hybrid_mean':corr_mean,'correction_scores':corr_scores}
  results.append(result);stream.write(json.dumps(result,ensure_ascii=False)+'\n');stream.flush()
  print(row['id'],'stat=',row['statistical'],'qwen=',generated,'hybrid=',hybrid,'corrected=',corrected,flush=True)
metadata['peak_gpu_allocated_bytes']=torch.cuda.max_memory_allocated() if device=='cuda' else 0
metadata['peak_gpu_reserved_bytes']=torch.cuda.max_memory_reserved() if device=='cuda' else 0
# Record process peak RSS separately from allocated CUDA memory.
class Counters(ctypes.Structure):
 _fields_=[('cb',ctypes.c_uint32),('faults',ctypes.c_uint32)]+[(name,ctypes.c_size_t) for name in ['peak_working','working','quota_peak_paged','quota_paged','quota_peak_nonpaged','quota_nonpaged','pagefile','peak_pagefile']]
counters=Counters();counters.cb=ctypes.sizeof(counters)
getter=ctypes.windll.psapi.GetProcessMemoryInfo;getter.argtypes=[ctypes.c_void_p,ctypes.POINTER(Counters),ctypes.c_uint32]
getter(ctypes.windll.kernel32.GetCurrentProcess(),ctypes.byref(counters),counters.cb)
metadata['peak_process_rss_bytes']=counters.peak_working
metadata_path.write_text(json.dumps(metadata,ensure_ascii=False,indent=2),encoding='utf-8')
print('EVALUATION COMPLETE',len(results),flush=True)
