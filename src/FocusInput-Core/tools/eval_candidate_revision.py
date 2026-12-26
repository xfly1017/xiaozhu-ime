"""Paired, full-consumption evaluation; no installed binaries or user data."""
import collections
import json
import os
import re
import statistics
import subprocess
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'build/candidate-revision-20261102'
OUT.mkdir(exist_ok=True)
cases=[]
for name in ['model_eval_cases.json','model_eval_holdout.json']:
    cases += json.loads((ROOT/'data'/name).read_text(encoding='utf-8'))
groups=collections.defaultdict(list)
for case in cases: groups[case['context']].append(case)
assets=ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
results=[]
for name,exe in [('baseline',ROOT/'build/system-review-20261101/baseline/build/Release/focus_core_probe.exe'),
                 ('revision',ROOT/'build-word-lm/Release/focus_core_probe.exe')]:
    rows=[]
    for context,items in groups.items():
        env=dict(os.environ,FOCUS_WORD_MODEL=str(assets/'word-model.bin'),
                 FOCUS_INPUT_CONTEXT_HEX=context.encode('utf-8').hex())
        env.pop('FOCUS_CONTEXT_MODEL',None)
        env.pop('FOCUS_FULL_KEYBOARD',None)
        command=[str(exe)]+[str(assets/n) for n in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']]
        run=subprocess.run(command+['--details']+[c['pinyin'].replace(' ','') for c in items],env=env,
                           capture_output=True,text=True,encoding='utf-8',check=True)
        actual={}
        for line in run.stdout.splitlines():
            fields=line.split('\t')
            actual[fields[0]]=[dict(zip(['word','suffix','label'],bytes.fromhex(v).decode('utf-8').split('\0'))) for v in fields[1:]]
        times={k:int(v)/1000 for k,v in re.findall(r'(\S+) query_us=(\d+)',run.stderr)}
        for case in items:
            raw=case['pinyin'].replace(' ',''); pool=actual[raw]
            complete=lambda c:c['word'] in case['expected'] and not c['suffix']
            rows.append(dict(case=case,top1=bool(pool) and complete(pool[0]),
                             top5=any(complete(c) for c in pool[:5]),candidates=pool[:10],ms=times[raw]))
    result=dict(variant=name,total=len(rows),top1=sum(r['top1'] for r in rows),
                top5=sum(r['top5'] for r in rows),p50_ms=statistics.median(r['ms'] for r in rows),rows=rows)
    results.append(result)
    print(name,result['top1'],result['top5'],result['p50_ms'],flush=True)
    (OUT/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding='utf-8')
before,after=results
for a,b in zip(before['rows'],after['rows']):
    if a['top1']!=b['top1']:
        print('improved' if b['top1'] else 'regressed',a['case']['id'],a['candidates'][:1],b['candidates'][:1],flush=True)
