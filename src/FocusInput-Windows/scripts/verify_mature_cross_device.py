"""Create one synthetic confirmed phrase through C ABI, then check account transport."""
import argparse,ctypes as C,json,shutil
from pathlib import Path
import focus_sync,mature_learning_sync

parser=argparse.ArgumentParser();parser.add_argument('--staged',action='store_true');parser.add_argument('--produce',action='store_true');parser.add_argument('--deleted',action='store_true');args=parser.parse_args()
root=Path(__file__).resolve().parents[1]
runtime=root/'build-mature-production/bin/resources/share/mature/runtime' if args.staged else mature_learning_sync.installed_runtime()
if args.staged:
    # The helper remains backwards compatible with the old knowledge protocol.
    focus_sync.APP.mkdir(parents=True,exist_ok=True)
    shutil.copy2(root/'build-mature-production/bin/focus_knowledge_crypto.exe',focus_sync.APP/'focus_knowledge_crypto.exe')
    mature_learning_sync.installed_runtime=lambda:runtime
native=mature_learning_sync.local_native(focus_sync);dll=native.dll
before=native.export()
if args.produce:
    P=C.c_void_p;N=C.c_size_t;G=C.c_uint64
    sig={'create':([C.c_char_p]*3,P),'destroy':([P],None),'type':([P,C.c_char_p],C.c_int),'set_correction':([P,C.c_int],C.c_int),
         'count':([P],N),'generation':([P],G),'text':([P,C.c_int,N,P,N],N),'select':([P,N,G],C.c_int),
         'complete':([P],C.c_int),'ack_commit':([P,C.c_int],C.c_int),'save':([P,C.c_char_p],C.c_int)}
    functions={}
    for name,(params,result) in sig.items():
        f=getattr(dll,'fm_'+name);f.argtypes=params;f.restype=result;functions[name]=f
    def text(s,field,index=0):
        size=functions['text'](s,field,index,None,0);b=C.create_string_buffer(size);functions['text'](s,field,index,b,size);return b.value.decode()
    assets=runtime.parent/'assets'
    session=functions['create'](str(assets/'sc.dict').encode(),str(assets/'zh_CN.lm').encode(),native.folder)
    if not session:raise RuntimeError('synthetic producer initialization failed')
    try:
        assert functions['set_correction'](session,2)
        assert functions['type'](session,b'suixizantan')
        target='随喜赞叹';index=next((i for i in range(functions['count'](session)) if text(session,3,i)==target),None)
        if index is None:raise RuntimeError('synthetic phrase not available; no dictionary patch applied')
        assert functions['select'](session,index,functions['generation'](session))
        assert functions['complete'](session) and text(session,2)==target
        assert functions['ack_commit'](session,1) and functions['save'](session,native.folder)
    finally:functions['destroy'](session)
mature_learning_sync.sync(focus_sync,focus_sync.refreshed_token())
if args.deleted:
    merged=native.export();native.merge(before)
    if native.export()!=merged:raise RuntimeError('old local state resurrected a deleted word')
document=native.export().decode();keys={(bytes.fromhex(f[1]).decode(),f[2]) for line in document.splitlines()[1:] if len(f:=line.split('\t'))==7 and f[0]=='W'}
report={'desktopPhrasePresent':('随喜赞叹',"sui'xi'zan'tan") in keys,'phonePhrasePresent':('师兄好',"shi'xiong'hao") in keys,
        'scope':'C ABI producer, production-account encrypted transport, actual local profile; staged runtime' if args.staged else 'installed native runtime and production-account encrypted transport'}
(root/('build-mature-adapter/mature-cross-device-deletion.json' if args.deleted else 'build-mature-adapter/mature-cross-device.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
if args.deleted and report['desktopPhrasePresent']:raise SystemExit('synthetic deletion did not propagate')
