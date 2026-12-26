"""Exercise Clang-built C ABI from Windows CPython; no product installation."""
import ctypes as C
import json,os,statistics,time,uuid,struct
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
BASE=ROOT/'build/mature-engine-baseline'
BUILD=BASE/'native-libime-1.1.14'
OUT=BASE/'abi-review';OUT.mkdir(exist_ok=True)
dirs=[os.add_dll_directory(str(p)) for p in [BUILD,BUILD/'bin',BASE/'windows-sdk/bin',BASE/'msys2/clang64/bin']]
dll=C.CDLL(str(BUILD/'libmature_session_bridge.dll'))
handle=C.c_void_p;size=C.c_size_t;u64=C.c_uint64;string=C.c_char_p
signatures={
 'abi_version':([],C.c_uint32),
 'create':([string,string,string],handle),'destroy':([handle],None),
 'error':([handle,size],size),'type':([handle,string],C.c_int),
 'clear':([handle],C.c_int),'cursor':([handle,size],C.c_int),'backspace':([handle],C.c_int),
 'set_correction':([handle,C.c_int],C.c_int),
 'generation':([handle],u64),'count':([handle],size),
 'text':([handle,C.c_int,size,handle,size],size),'candidate_end':([handle,size],size),
 'candidate_read':([handle,size,u64,C.POINTER(size),handle,size],size),
 'selected_length':([handle],size),'select':([handle,size,u64],C.c_int),
 'complete':([handle],C.c_int),'ack_commit':([handle,C.c_int],C.c_int),
 'save':([handle,string],C.c_int)}
for name,(args,result) in signatures.items():
 f=getattr(dll,'fm_'+name);f.argtypes=args;f.restype=result;globals()[name]=f

def encode(s):return str(s).encode('utf-8')
def err():
 n=error(None,0);b=C.create_string_buffer(n);error(b,n);return b.value.decode('utf-8')
def text(s,field,index=0):
 n=dll.fm_text(s,field,index,None,0)
 if not n:raise RuntimeError(err())
 b=C.create_string_buffer(n);dll.fm_text(s,field,index,b,n);return b.value.decode('utf-8')
def new(user=None):
 s=create(encode(BASE/'native-data/sc.dict'),encode(BASE/'native-data/zh_CN.lm'),encode(user) if user else None)
 if not s:raise RuntimeError(err())
 return s
def pool(s):
 g=generation(s);result=[]
 for i in range(count(s)):
  end=size();n=candidate_read(s,i,g,C.byref(end),None,0)
  if not n:raise RuntimeError(err())
  b=C.create_string_buffer(n)
  if candidate_read(s,i,g,C.byref(end),b,n)!=n:raise RuntimeError(err())
  result.append(dict(text=b.value.decode('utf-8'),end=end.value))
 return result
checks=[]
def check(name,ok,evidence=None):
 checks.append(dict(name=name,passed=bool(ok),evidence=evidence));print(name,bool(ok),flush=True)

s=new()
try:
 check('abi-version',abi_version()==1)
 g=generation(s)
 check('reject-unknown-correction-profile',not set_correction(s,2) and generation(s)==g)
 check('enable-qwerty-empty',set_correction(s,1) and generation(s)>g)
 check('restore-default-correction',set_correction(s,0))
 check('null-input-rejected',not dll.fm_type(None,b'nihao') and bool(err()))
 check('invalid-ascii-rejected',not dll.fm_type(s,b'ni!hao') and text(s,0)=='')
 check('input',dll.fm_type(s,b'bijiaoqiang'))
 g=generation(s)
 check('reject-profile-change-during-composition',not set_correction(s,1) and generation(s)==g and text(s,0)=='bijiaoqiang')
 p=pool(s);i=next(i for i,c in enumerate(p) if c['text']=='比较')
 g=generation(s)
 end=size(999);tiny=C.create_string_buffer(1)
 needed=candidate_read(s,i,g,C.byref(end),tiny,1)
 check('atomic-candidate-short-buffer',needed==len('比较'.encode('utf-8'))+1 and tiny.raw==b'\0' and end.value==6)
 check('candidate-end-required',not candidate_read(s,i,g,None,None,0))
 check('candidate-consumes-six',p[i]['end']==6,p[i])
 check('prefix-select',select(s,i,g) and selected_length(s)==6 and not complete(s))
 end=size(999);untouched=C.create_string_buffer(b'unchanged')
 check('stale-read-no-output-mutation',not candidate_read(s,0,g,C.byref(end),untouched,len(untouched)) and end.value==999 and untouched.value==b'unchanged')
 remaining=pool(s)
 check('selected-prefix-candidate-range',any(c['text']=='强' and c['end']==11 for c in remaining),remaining[:5])
 check('reject-old-generation',not select(s,0,g) and 'stale' in err())
 check('reject-premature-learning',not ack_commit(s,1) and selected_length(s)==6)
 check('undo-prefix',backspace(s) and selected_length(s)==0 and text(s,0)=='bijiaoqiang')
 check('reject-bad-index',not select(s,count(s)+1,generation(s)))
 i=next(i for i,c in enumerate(pool(s)) if c['text']=='比较强')
 check('full-select',select(s,i,generation(s)) and complete(s))
 check('commit-ack-clears',ack_commit(s,0) and text(s,0)=='')
 check('double-ack-rejected',not ack_commit(s,1))
 dll.fm_type(s,b'nihao');g=generation(s);clear(s)
 check('cancel-invalidates-candidate',not select(s,0,g) and text(s,0)=='')
 dll.fm_type(s,b'huoxuan');cursor(s,2);backspace(s);cursor(s,2);dll.fm_type(s,b'u')
 check('middle-edit',text(s,0)=='houxuan',text(s,0))
 clear(s)
 check('overlength-rejected',not dll.fm_type(s,b'a'*65) and text(s,0)=='')
 user=OUT/('学习-'+uuid.uuid4().hex)
 dll.fm_type(s,b'bijiaoqiang');select(s,0,generation(s));ack_commit(s,1)
 ok=save(s,encode(user));message=err()
 check('explicit-save',ok,message)
 if not ok:raise RuntimeError(message)
 restored=new(user)
 try:
  check('new-instance-load',bool(restored))
  saved=OUT/('restored-'+uuid.uuid4().hex)
  check('resave',save(restored,encode(saved)))
  snapshot=(user/'learning.snapshot').read_bytes()
  check('snapshot-binary-roundtrip',snapshot==(saved/'learning.snapshot').read_bytes())
  check('replace-existing-snapshot',save(restored,encode(saved)) and snapshot==(saved/'learning.snapshot').read_bytes())
  legacy=OUT/('legacy-'+uuid.uuid4().hex);legacy.mkdir()
  ds,hs=struct.unpack_from('<QQ',snapshot,8)
  (legacy/'user.dict').write_bytes(snapshot[24:24+ds])
  (legacy/'user.history').write_bytes(snapshot[24+ds:24+ds+hs])
  old=new(legacy)
  try:
   check('legacy-load-and-migrate',save(old,encode(legacy)) and (legacy/'user.dict').exists() and (legacy/'user.history').exists() and (legacy/'learning.snapshot').read_bytes()==snapshot)
  finally:destroy(old)
  for label,data in [('truncated',snapshot[:20]),('version',b'UNKNOWN!'+snapshot[8:]),
                     ('checksum',snapshot[:-1]+bytes([snapshot[-1]^1])),
                     ('oversize',snapshot[:8]+struct.pack('<Q',2**63)+snapshot[16:])]:
   broken=OUT/(label+'-'+uuid.uuid4().hex);broken.mkdir()
   (broken/'learning.snapshot').write_bytes(data)
   result=create(encode(BASE/'native-data/sc.dict'),encode(BASE/'native-data/zh_CN.lm'),encode(broken))
   check('reject-snapshot-'+label,not result and bool(err()))
   if result:destroy(result)
  kernel=C.WinDLL('kernel32',use_last_error=True)
  kernel.CreateFileW.argtypes=[C.c_wchar_p,C.c_uint32,C.c_uint32,handle,C.c_uint32,C.c_uint32,handle]
  kernel.CreateFileW.restype=handle;kernel.CloseHandle.argtypes=[handle];kernel.CloseHandle.restype=C.c_int
  dll.fm_type(restored,b'nihao');select(restored,0,generation(restored));ack_commit(restored,1)
  locked=kernel.CreateFileW(str(saved/'learning.snapshot'),0x80000000,1,None,3,0,None)
  if locked==C.c_void_p(-1).value:raise C.WinError(C.get_last_error())
  try:
   check('blocked-replace-preserves-old',not save(restored,encode(saved)) and (saved/'learning.snapshot').read_bytes()==snapshot)
  finally:kernel.CloseHandle(locked)
  after_failure=new(saved)
  try:check('load-after-save-failure',bool(after_failure))
  finally:destroy(after_failure)
  check('retry-persists-new-learning',save(restored,encode(saved)) and (saved/'learning.snapshot').read_bytes()!=snapshot)
  (saved/'learning.snapshot.interrupted').write_bytes(b'incomplete')
  ignored=new(saved)
  try:check('ignore-uncommitted-temporary',bool(ignored))
  finally:destroy(ignored)
 finally:destroy(restored)
finally:destroy(s)

cases=[]
for name in ['model_eval_cases.json','model_eval_holdout.json']:
 cases += [c for c in json.loads((ROOT/'data'/name).read_text(encoding='utf-8')) if not c['context']]
rows=[];s=new()
try:
 for c in cases:
  clear(s);raw=c['pinyin'].replace(' ','');start=time.perf_counter()
  if not dll.fm_type(s,encode(raw)):raise RuntimeError(err())
  candidates=pool(s);ms=(time.perf_counter()-start)*1000
  eligible=lambda v:v['text'] in c['expected'] and v['end']==len(raw)
  rows.append(dict(case=c,candidates=candidates[:10],top1=bool(candidates) and eligible(candidates[0]),
                   top5=any(eligible(v) for v in candidates[:5]),ms=ms))
finally:destroy(s)
result=dict(checks=checks,total=len(rows),top1=sum(r['top1'] for r in rows),
            top5=sum(r['top5'] for r in rows),p50_ms=statistics.median(r['ms'] for r in rows),rows=rows)
(OUT/'results.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
print('CONTRACTS',sum(c['passed'] for c in checks),'/',len(checks),'BATCH',result['top1'],result['top5'],'/',len(rows),flush=True)
raise SystemExit(any(not c['passed'] for c in checks))
