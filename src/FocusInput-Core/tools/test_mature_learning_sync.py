"""Synthetic profiles only: same native merge implementation on both keyboard modes."""
import ctypes as C,json,tempfile
from pathlib import Path
from evaluate_ninekey import Native,BASE,OUT,KEYS

checks={}
def api(native):
    dll=native.dll
    for name,args,result in [('export',[C.c_char_p,C.c_void_p,C.c_size_t],C.c_size_t),('merge',[C.c_char_p,C.c_char_p],C.c_int),('forget',[C.c_char_p]*3,C.c_int)]:
        f=getattr(dll,'fm_learning_'+name);f.argtypes=args;f.restype=result
    return dll
def export(dll,folder):
    path=str(folder).encode();size=dll.fm_learning_export(path,None,0);assert size
    b=C.create_string_buffer(size);assert dll.fm_learning_export(path,b,size);return b.value
def row(word,reading,device='1'*32,count=3):
    return f'W\t{word.encode().hex()}\t{reading}\t0\t-\t{device}\t{count}\n'.encode()
def merge(dll,folder,text):assert dll.fm_learning_merge(str(folder).encode(),text)
def open_profile(folder):
    n=Native();n.f['destroy'](n.s)
    n.s=n.f['create'](str(BASE/'native-data/sc.dict').encode(),str(BASE/'native-data/zh_CN.lm').encode(),str(folder).encode());assert n.s;return n

with tempfile.TemporaryDirectory(prefix='focus-sync-contract-') as temporary:
    root=Path(temporary);a=root/'a';b=root/'b'
    n=Native();dll=api(n);header=b'focus-mature-learning-v1\n'
    first=header+row('随喜赞叹',"sui'xi'zan'tan")
    second=header+row('清风明月',"qing'feng'ming'yue",'2'*32,4)
    merge(dll,a,first);merge(dll,a,second);merge(dll,b,second);merge(dll,b,first)
    checks['commutative-merge']=export(dll,a)==export(dll,b)
    old=export(dll,a);merge(dll,a,old);merge(dll,a,first)
    checks['idempotent-repeated-sync']=export(dll,a)==old
    checks['invalid-atomic']=not dll.fm_learning_merge(str(a).encode(),header+b'W\tbad\n') and export(dll,a)==old
    checks['mismatched-reading-rejected']=not dll.fm_learning_merge(str(a).encode(),header+row('师',"shi'xiong")) and export(dll,a)==old
    checks['invalid-delete-preserves-state']=not dll.fm_learning_forget(str(a).encode(),'师'.encode(),b"shi'xiong") and export(dll,a)==old
    bounded=root/'bounded'
    merge(dll,bounded,header+row('合',"he",count=1))
    small=export(dll,bounded)
    merge(dll,bounded,header+row('合',"he",count=1000000))
    checks['million-uses-remain-one-counter']=len(export(dll,bounded))<=len(small)+6
    before_bound=export(dll,bounded)
    too_many=header+b''.join(row(chr(0x4e00+i),'yi') for i in range(10001))
    checks['capacity-error-preserves-existing-state']=not dll.fm_learning_merge(str(bounded).encode(),too_many) and export(dll,bounded)==before_bound
    for mode in [2,3]:
        profile=open_profile(a)
        try:
            raw='suixizantan' if mode==2 else 'suixizantan'.translate(KEYS)
            result=profile.query(raw,mode)
            checks[f'import-recall-mode-{mode}']=any(c['word']=='随喜赞叹' and c['end']==len(raw) for c in result['candidates'])
        finally:profile.close()
    left=open_profile(a);right=open_profile(a)
    try:
        for profile in [left,right]:
            result=profile.query('qingfengmingyue',2)
            index=next(i for i,c in enumerate(result['candidates']) if c['word']=='清风明月')
            assert profile.f['select'](profile.s,index,profile.f['generation'](profile.s))
        for profile in [left,right]:
            assert profile.f['ack_commit'](profile.s,1)
            assert profile.f['save'](profile.s,str(a).encode())
        rows=[line.split(b'\t') for line in export(dll,a).splitlines() if line.startswith(b'W\t')]
        total=sum(int(r[6]) for r in rows if r[2]==b"qing'feng'ming'yue")
        checks['stale-session-saves-preserve-both-commits']=total==6
    finally:left.close();right.close()
    old=export(dll,a)
    assert dll.fm_learning_forget(str(a).encode(),'随喜赞叹'.encode(),b"sui'xi'zan'tan")
    deleted=export(dll,a);merge(dll,a,old);merge(dll,b,deleted);merge(dll,a,export(dll,b))
    checks['offline-old-state-cannot-resurrect']=export(dll,a)==deleted and export(dll,b)==deleted
    # A fresh explicit learn references the known deletion epoch.
    fields=next(line.split(b'\t') for line in deleted.splitlines() if line.startswith(b'D\t'))
    relearn=deleted+b'W\t'+b'\t'.join(fields[1:])+b'\t'+b'3'*32+b'\t1\n'
    merge(dll,a,relearn);merge(dll,b,export(dll,a))
    checks['relearn-after-known-delete']=export(dll,a)==export(dll,b) and b'3'*32 in export(dll,b)
    stale=open_profile(a)
    try:
        result=stale.query('qingfengmingyue',2)
        index=next(i for i,c in enumerate(result['candidates']) if c['word']=='清风明月')
        assert stale.f['select'](stale.s,index,stale.f['generation'](stale.s))
        assert dll.fm_learning_forget(str(a).encode(),'清风明月'.encode(),b"qing'feng'ming'yue")
        before=export(dll,a)
        assert stale.f['ack_commit'](stale.s,1)
        assert stale.f['save'](stale.s,str(a).encode())
        checks['inflight-old-selection-cannot-resurrect-delete']=export(dll,a)==before
    finally:stale.close()
    n.close()
report={'checks':checks,'scope':'disposable synthetic profiles, no personal data'}
(OUT/'mature-learning-sync-contract.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2));raise SystemExit(0 if all(checks.values()) else 1)
