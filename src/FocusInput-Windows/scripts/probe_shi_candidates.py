"""Read-only named regression probe; never dump private learning or arbitrary candidates."""
import ctypes as C,json
from pathlib import Path
import focus_sync,mature_learning_sync
runtime=mature_learning_sync.installed_runtime()
directory=__import__('os').add_dll_directory(str(runtime));dll=C.CDLL(str(runtime/'libmature_session_bridge.dll'))
P=C.c_void_p;N=C.c_size_t;G=C.c_uint64
for name,args,result in [('create',[C.c_char_p]*3,P),('destroy',[P],None),('set_correction',[P,C.c_int],C.c_int),('type',[P,C.c_char_p],C.c_int),('count',[P],N),('text',[P,C.c_int,N,P,N],N),('candidate_read',[P,N,G,C.POINTER(N),P,N],N),('generation',[P],G)]:
 f=getattr(dll,'fm_'+name);f.argtypes=args;f.restype=result
assets=runtime.parent/'assets';report={}
for name,user in [('clean',None),('local',str(focus_sync.ROOT/'mature-test-v1/mature-local').encode())]:
 s=dll.fm_create(str(assets/'sc.dict').encode(),str(assets/'zh_CN.lm').encode(),user)
 if not s:raise RuntimeError('decoder initialization failed')
 try:
  assert dll.fm_set_correction(s,2) and dll.fm_type(s,b'shi')
  pool=[];ends=[];generation=dll.fm_generation(s)
  for i in range(dll.fm_count(s)):
   size=dll.fm_text(s,3,i,None,0);buffer=C.create_string_buffer(size);dll.fm_text(s,3,i,buffer,size);word=buffer.value.decode()
   end=N();dll.fm_candidate_read(s,i,generation,C.byref(end),None,0)
   pool.append(word);ends.append(end.value)
  shown=[];phrases=0
  for i,word in enumerate(pool):
   if not any('\u3400'<=c<='\u9fff' for c in word) or any(c.isascii() and c.isalnum() for c in word):continue
   if len(word)>1:
    phrases+=1
    if phrases>6:continue
   shown.append((word,i,ends[i]))
  report[name]={'nativeCount':len(pool),'targetNativeRanks':[i+1 for i,w in enumerate(pool) if w=='时'],
   'filteredCount':len(shown),'targetFilteredRanks':[i+1 for i,v in enumerate(shown) if v[0]=='时'],
   'targetEnds':[e for w,i,e in shown if w=='时'],
   'knownCommonFirstPositions':{w:next((i+1 for i,v in enumerate(shown) if v[0]==w),None) for w in ['是','时','事','十','使','师','试','诗']}}
 finally:dll.fm_destroy(s)
print(json.dumps(report,ensure_ascii=True,indent=2))
(Path(__file__).resolve().parents[1]/'build-mature-adapter/shi-candidate-probe.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
