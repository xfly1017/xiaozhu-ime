"""Fixed synthetic corpus comparison; never reads personal learning or changes models."""
import csv
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import statistics
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT/'build/mature-engine-baseline'
OUT = BASE/'ninekey-prototype'
KEYS = str.maketrans('abcdefghijklmnopqrstuvwxyz', '22233344455566677778889999')


class Native:
    def __init__(self):
        self.dirs = [os.add_dll_directory(str(p)) for p in
            [OUT/'native', OUT/'native/bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']]
        self.dll = C.CDLL(str(OUT/'native/libmature_session_bridge.dll'))
        P, N, G = C.c_void_p, C.c_size_t, C.c_uint64
        signatures = {'create':([C.c_char_p]*3,P),'destroy':([P],None),
            'set_correction':([P,C.c_int],C.c_int),'type':([P,C.c_char_p],C.c_int),
            'clear':([P],C.c_int),'count':([P],N),'generation':([P],G),
            'text':([P,C.c_int,N,P,N],N),'candidate_pinyin':([P,N,G,P,N],N),
            'candidate_end':([P,N],N),'backspace':([P],C.c_int),'raw_cursor':([P],N),
            'preedit_cursor':([P],N),'cursor':([P,N],C.c_int)}
        signatures.update({'select':([P,N,G],C.c_int),'ack_commit':([P,C.c_int],C.c_int),
                           'save':([P,C.c_char_p],C.c_int)})
        self.f = {}
        for name,(args,result) in signatures.items():
            f = getattr(self.dll,'fm_'+name); f.argtypes=args; f.restype=result; self.f[name]=f
        self.s=self.f['create'](str(BASE/'native-data/sc.dict').encode(),str(BASE/'native-data/zh_CN.lm').encode(),None)
        if not self.s or not self.f['set_correction'](self.s,3): raise RuntimeError('native create failed')

    def read(self,name,*args):
        f=self.f[name]; n=f(self.s,*args,None,0)
        if not n: raise RuntimeError('native read failed: '+name)
        b=C.create_string_buffer(n); f(self.s,*args,b,n); return b.value.decode('utf-8')

    def text(self,field): return self.read('text',field,0)

    def query(self,raw,mode=3):
        if not self.f['clear'](self.s) or not self.f['set_correction'](self.s,mode): raise RuntimeError('reset failed')
        started=time.perf_counter_ns()
        if not self.f['type'](self.s,raw.encode()): raise RuntimeError('type failed')
        micros=(time.perf_counter_ns()-started)//1000
        g=self.f['generation'](self.s)
        candidates=[{'word':self.read('text',3,i), 'pinyin':self.read('candidate_pinyin',i,g),
            'end':self.f['candidate_end'](self.s,i)} for i in range(min(48,self.f['count'](self.s)))]
        return {'preedit':self.text(1),'us':micros,'candidates':candidates}

    def close(self): self.f['destroy'](self.s)


def main():
    cases=list(csv.DictReader((ROOT/'tools/ninekey_eval/cases.tsv').open(encoding='utf-8'),delimiter='\t'))
    for case in cases: case['raw']=case['pinyin'].replace(' ','').translate(KEYS)
    cmake='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
    for command in [[cmake,'-S',str(ROOT/'tools/ninekey_eval'),'-B',str(ROOT/'build/ninekey-eval'),
                     '-G','Visual Studio 17 2022','-A','x64'],
                    [cmake,'--build',str(ROOT/'build/ninekey-eval'),'--config','Release','--target','legacy_ninekey_probe','-j','4']]:
        subprocess.run(command,check=True,stdout=subprocess.DEVNULL)
    assets=ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
    old=subprocess.run([str(ROOT/'build/ninekey-eval/Release/legacy_ninekey_probe.exe'),
        *[str(assets/p) for p in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml','word-model.bin']]],
        input='\n'.join(c['raw'] for c in cases)+'\n',text=True,encoding='utf-8',capture_output=True,check=True,timeout=180)
    legacy=[]
    for line in old.stdout.splitlines():
        parts=line.split('\t'); candidates=[]
        for encoded in parts[2:]:
            word,suffix=encoded.split(':',1)
            candidates.append({'word':bytes.fromhex(word).decode('utf-8'),'end':len(parts[0])-len(suffix)})
        legacy.append({'us':int(parts[1]),'candidates':candidates})
    if len(legacy)!=len(cases): raise RuntimeError('legacy output count mismatch')
    native=Native()
    rows=[]; traces=[]
    try:
        for case,older in zip(cases,legacy):
            mature=native.query(case['raw'])
            full=native.query(case['pinyin'].replace(' ',''),2)
            row=dict(case)
            for name,result in [('legacy',older),('mature',mature),('full',full)]:
                matches=[i+1 for i,c in enumerate(result['candidates']) if c['word']==case['target'] and c['end']==len(case['raw'])]
                row[name]={'rank':min(matches) if matches else None,**result}
            rows.append(row)
        # Collect every prefix and every reverse deletion; no candidate rewriting.
        for letters in ['shixionghao','jintiantianqi','bijiaoqiang','zhongguoren']:
            raw=letters.translate(KEYS)
            native.f['clear'](native.s); native.f['set_correction'](native.s,3)
            for key in raw:
                started=time.perf_counter_ns(); native.f['type'](native.s,key.encode())
                traces.append({'operation':'append','raw':native.text(0),'preedit':native.text(1),
                    'cursor':native.f['preedit_cursor'](native.s),'us':(time.perf_counter_ns()-started)//1000})
            for _ in raw:
                native.f['backspace'](native.s)
                traces.append({'operation':'delete','raw':native.text(0),'preedit':native.text(1),
                    'cursor':native.f['preedit_cursor'](native.s)})
            native.query(raw)
            for position in range(len(raw)+1):
                if not native.f['cursor'](native.s,position): raise RuntimeError('cursor failed')
                preedit=native.text(1)
                actual=native.f['preedit_cursor'](native.s)
                expected=0
                if position:
                    letters_seen=0
                    for i,ch in enumerate(preedit):
                        if ch.isalpha(): letters_seen+=1
                        if letters_seen==position: expected=i+1; break
                traces.append({'operation':'cursor','raw':raw,'position':position,'preedit':preedit,
                    'cursor':actual,'expected_cursor':expected})
    finally: native.close()
    summary={}
    for split in ['development','validation','all']:
        group=[r for r in rows if split=='all' or r['split']==split]
        summary[split]={'count':len(group)}
        for engine in ['legacy','mature','full']:
            summary[split][engine]={'top1':sum(r[engine]['rank']==1 for r in group),
                'top8':sum(r[engine]['rank'] is not None and r[engine]['rank']<=8 for r in group),
                'median_us':statistics.median(r[engine]['us'] for r in group),
                'max_us':max(r[engine]['us'] for r in group)}
    # Contract gate is separate from semantic target accuracy.
    gates={'no_digits_in_preedit':all(not any(ch.isdigit() for ch in t['preedit']) for t in traces),
           'cursor_within_preedit':all(t['cursor']<=len(t['preedit'].encode()) for t in traces),
           'preedit_encodes_to_raw':all(t['preedit'].replace(' ','').replace("'",'').translate(KEYS)==t['raw'] for t in traces),
           'cursor_exact_mapping':all(t['cursor']==t['expected_cursor'] for t in traces if t['operation']=='cursor'),
           'raw_preserved_on_append':all(t['raw'].isdigit() for t in traces if t['operation']=='append')}
    report={'summary':summary,'gates':gates,'rows':rows,'traces':traces,
        'method':'50 fixed synthetic cases, no private learning, first 48 native candidates; top8 includes prefix candidates; desktop query timing excludes extraction',
        'fixtures_sha256':hashlib.sha256((ROOT/'tools/ninekey_eval/cases.tsv').read_bytes()).hexdigest()}
    (OUT/'evaluation.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({'summary':summary,'gates':gates},indent=2))
    raise SystemExit(0 if all(gates.values()) else 1)


if __name__=='__main__': main()
