"""Inspect only named synthetic targets through the real desktop decoder."""
import argparse,ctypes as C,json
from pathlib import Path
import focus_sync,mature_learning_sync
parser=argparse.ArgumentParser();parser.add_argument('--staged',action='store_true');args=parser.parse_args()
root=Path(__file__).resolve().parents[1]
runtime=root/'build-mature-production/bin/resources/share/mature/runtime' if args.staged else mature_learning_sync.installed_runtime()
native=mature_learning_sync.NativeLearning(runtime,focus_sync.ROOT/'mature-test-v1/mature-local');dll=native.dll
P=C.c_void_p;N=C.c_size_t
for name,params,result in [('create',[C.c_char_p]*3,P),('destroy',[P],None),('set_correction',[P,C.c_int],C.c_int),('type',[P,C.c_char_p],C.c_int),('clear',[P],C.c_int),('count',[P],N),('text',[P,C.c_int,N,P,N],N)]:
    f=getattr(dll,'fm_'+name);f.argtypes=params;f.restype=result
assets=runtime.parent/'assets'
session=dll.fm_create(str(assets/'sc.dict').encode(),str(assets/'zh_CN.lm').encode(),native.folder)
if not session:raise RuntimeError('decoder init failed')
def read(field,index=0):
    size=dll.fm_text(session,field,index,None,0);b=C.create_string_buffer(size);dll.fm_text(session,field,index,b,size);return b.value.decode()
checks={}
try:
    assert dll.fm_set_correction(session,2)
    for name,raw,target,reading in [('phone','shixionghao','师兄好','shi xiong hao'),('desktop','suixizantan','随喜赞叹','sui xi zan tan')]:
        assert dll.fm_clear(session) and dll.fm_type(session,raw.encode())
        candidates=[read(3,i) for i in range(min(8,dll.fm_count(session)))]
        checks[name+'-phrase-top8']=target in candidates
        checks[name+'-phrase-top1']=bool(candidates) and candidates[0]==target
        checks[name+'-preedit']=read(1)==reading
finally:dll.fm_destroy(session)
report={'checks':checks,'scope':'staged desktop native decoder, actual merged account profile' if args.staged else 'installed desktop decoder, actual merged account profile'}
(root/'build-mature-adapter/mature-synced-recall.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
raise SystemExit(0 if all(checks.values()) else 1)
