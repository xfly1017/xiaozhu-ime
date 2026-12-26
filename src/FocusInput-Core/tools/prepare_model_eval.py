"""Freeze statistical-model outputs before testing Qwen. No user snapshots loaded."""
import ctypes,json,os,re,subprocess,threading,time
import sys
from functools import lru_cache
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'build/model-evaluation';OUT.mkdir(parents=True,exist_ok=True)
ASSETS=ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
CASES=json.loads((ROOT/'data/model_eval_cases.json').read_text(encoding='utf-8'))
ALL_SWAPS='--all-swaps' in sys.argv
readings={}
for name in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']:
 for line in (ASSETS/name).read_text(encoding='utf-8').split('...\n',1)[1].splitlines():
  fields=line.split('\t')
  if len(fields)>=2:readings.setdefault(fields[0],set()).add(fields[1].replace(' ',''))
def matches_spelling(word,code):
 @lru_cache(None)
 def visit(i,j):
  if i==len(word):return j==len(code)
  for end in range(i+1,len(word)+1):
   for reading in readings.get(word[i:end],()):
    if code.startswith(reading,j) and visit(end,j+len(reading)):return True
  return False
 return visit(0,0)
class Counters(ctypes.Structure):
 _fields_=[('cb',ctypes.c_uint32),('faults',ctypes.c_uint32)]+[(name,ctypes.c_size_t) for name in ['peak_working','working','quota_peak_paged','quota_paged','quota_peak_nonpaged','quota_nonpaged','pagefile','peak_pagefile']]
memory=ctypes.windll.psapi.GetProcessMemoryInfo
memory.argtypes=[ctypes.c_void_p,ctypes.POINTER(Counters),ctypes.c_uint32]
def run(command,env):
 process=subprocess.Popen(command,env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
 peak=[0];done=threading.Event()
 def monitor():
  while not done.wait(.01):
   counters=Counters();counters.cb=ctypes.sizeof(counters)
   if memory(int(process._handle),ctypes.byref(counters),counters.cb):peak[0]=max(peak[0],counters.peak_working)
 thread=threading.Thread(target=monitor);thread.start()
 stdout,stderr=process.communicate();done.set();thread.join()
 if process.returncode:raise RuntimeError(stderr.decode('utf-8',errors='replace'))
 return stdout.decode('utf-8'),stderr.decode('utf-8'),peak[0]
rows=[]
for case in CASES:
 code=case['pinyin'].replace(' ','').lower();variants=[code]
 if ALL_SWAPS or case['group']=='typo':
  for i in range(len(code)-1):
   if code[i]!=code[i+1]:variants.append(code[:i]+code[i+1]+code[i]+code[i+2:])
 variants=list(dict.fromkeys(variants))
 env=os.environ.copy();env.pop('FOCUS_INPUT_CONTEXT',None)
 env['FOCUS_INPUT_CONTEXT_HEX']=case['context'].encode('utf-8').hex()
 env['FOCUS_CONTEXT_MODEL']=str(ROOT/'build/word-model.bin')
 command=[str(ROOT/'build-word-lm/Release/focus_core_probe.exe'),*[str(ASSETS/name) for name in
  ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']],'--details',*variants]
 stdout,stderr,peak=run(command,env)
 actual={}
 for line in stdout.splitlines():
  fields=line.split('\t');candidates=[]
  for value in fields[1:]:
   parts=bytes.fromhex(value).decode('utf-8').split('\0')
   candidates.append({'word':parts[0],'suffix':parts[1],'label':parts[2]})
  actual[fields[0]]=candidates
 timings={code:int(us)/1000 for code,us in re.findall(r'(\S+) query_us=(\d+)',stderr)}
 # Full-coverage candidates only; a selectable prefix with remaining pinyin cannot
 # compete fairly against a complete phrase in the neural reranking stage.
 def eligible(item,variant):
  return not item['suffix'] and (case['group']=='abbreviation' or matches_spelling(item['word'],variant))
 raw_pool=[item['word'] for item in actual[code] if eligible(item,code)]
 corrected_pool=list(dict.fromkeys(word for variant in variants for word in
   [item['word'] for item in actual[variant] if eligible(item,variant)]))
 rows.append({**case,'code':code,'statistical':actual[code][0]['word'] if actual[code] else '',
  'candidates':actual[code],'raw_pool':raw_pool,'correction_pool':corrected_pool,
  'stat_ms':timings[code],'correction_search_ms':sum(timings.values()),
  'stat_load_ms':int(re.search(r'load_ms=(\d+)',stderr)[1]),'stat_peak_rss_bytes':peak,
  'variant_count':len(variants)})
 if len(rows)%10==0:print('prepared',len(rows),'/',len(CASES),flush=True)
(OUT/('prepared-all-swaps.json' if ALL_SWAPS else 'prepared.json')).write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf-8')
print('statistical top1',sum(r['statistical'] in r['expected'] for r in rows),'/',len(rows),flush=True)
print('raw pool recall',sum(any(w in r['raw_pool'] for w in r['expected']) for r in rows),flush=True)
print('correction pool recall',sum(any(w in r['correction_pool'] for w in r['expected']) for r in rows),flush=True)
