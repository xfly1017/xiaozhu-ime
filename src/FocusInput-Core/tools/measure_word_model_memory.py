"""Sample peak Windows RSS for each model in its own fresh probe process."""
import argparse,ctypes,json,os,subprocess,threading
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];ASSETS=ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--full',action='store_true');args=parser.parse_args()
class Counters(ctypes.Structure):
 _fields_=[('cb',ctypes.c_uint32),('faults',ctypes.c_uint32)]+[(name,ctypes.c_size_t) for name in ['peak_working','working','quota_peak_paged','quota_paged','quota_peak_nonpaged','quota_nonpaged','pagefile','peak_pagefile']]
get_memory=ctypes.windll.psapi.GetProcessMemoryInfo
get_memory.argtypes=[ctypes.c_void_p,ctypes.POINTER(Counters),ctypes.c_uint32]
results=[]
for model in json.loads((ROOT/'build'/('word-model-full-variants.json' if args.full else 'word-model-large-variants.json')).read_text(encoding='utf-8')):
 env=os.environ.copy();env['FOCUS_CONTEXT_MODEL']=str(ROOT/'build'/model['file'])
 env.pop('FOCUS_INPUT_CONTEXT',None);env.pop('FOCUS_INPUT_CONTEXT_HEX',None)
 process=subprocess.Popen([str(ROOT/'build-word-lm/Release/focus_core_probe.exe'),*[str(ASSETS/name) for name in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']], 'juliyoudianyuan','fujinyoudianyuan'],env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
 peak=[0];done=threading.Event()
 def monitor():
  while not done.wait(.005):
   counters=Counters();counters.cb=ctypes.sizeof(counters)
   if get_memory(int(process._handle),ctypes.byref(counters),counters.cb):peak[0]=max(peak[0],counters.peak_working)
 thread=threading.Thread(target=monitor);thread.start()
 stdout,stderr=process.communicate();done.set();thread.join()
 if process.returncode:raise RuntimeError(stderr.decode('utf-8',errors='replace'))
 results.append({'file':model['file'],'peak_rss_bytes':peak[0]})
 print(model['file'],round(peak[0]/1024**2,1),'MiB',flush=True)
(ROOT/'build/model-evaluation'/('full-model-memory.json' if args.full else 'large-model-memory.json')).write_text(json.dumps(results,indent=2),encoding='utf-8')
