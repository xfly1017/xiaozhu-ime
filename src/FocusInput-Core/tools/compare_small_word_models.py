"""Compare model-size choices without altering packaged client resources."""
import argparse,collections,json,os,re,statistics,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];ASSETS=ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--large',action='store_true')
parser.add_argument('--full',action='store_true')
args=parser.parse_args()
cases=json.loads((ROOT/'data/model_eval_cases.json').read_text(encoding='utf-8'))
if args.large or args.full:cases+=json.loads((ROOT/'data/model_eval_holdout.json').read_text(encoding='utf-8'))
groups=collections.defaultdict(list)
for case in cases:groups[case['context']].append(case)
manifest='word-model-full-variants.json' if args.full else 'word-model-large-variants.json' if args.large else 'word-model-variants.json'
models=json.loads((ROOT/'build'/manifest).read_text(encoding='utf-8'))
results=[]
for model in models:
 rows=[];loads=[]
 for context,items in groups.items():
  env=os.environ.copy();env.pop('FOCUS_INPUT_CONTEXT',None)
  env['FOCUS_INPUT_CONTEXT_HEX']=context.encode('utf-8').hex()
  env['FOCUS_CONTEXT_MODEL']=str(ROOT/'build'/model['file'])
  command=[str(ROOT/'build-word-lm/Release/focus_core_probe.exe'),*[str(ASSETS/name) for name in
   ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']],'--details',
   *dict.fromkeys(case['pinyin'].replace(' ','') for case in items)]
  completed=subprocess.run(command,env=env,capture_output=True,encoding='utf-8',check=True)
  actual={}
  for line in completed.stdout.splitlines():
   fields=line.split('\t');actual[fields[0]]=[bytes.fromhex(value).decode('utf-8').split('\0')[0] for value in fields[1:]]
  times={code:int(us)/1000 for code,us in re.findall(r'(\S+) query_us=(\d+)',completed.stderr)}
  loads.append(int(re.search(r'load_ms=(\d+)',completed.stderr)[1]))
  for case in items:
   code=case['pinyin'].replace(' ','');word=actual[code][0] if actual[code] else ''
   rows.append({**case,'actual':word,'correct':word in case['expected'],
    'top5_correct':any(w in actual[code][:5] for w in case['expected']),'query_ms':times[code]})
 times=sorted(r['query_ms'] for r in rows)
 result={**model,'correct':sum(r['correct'] for r in rows),'total':len(rows),
  'p50_ms':statistics.median(times),'p95_ms':times[int((len(times)-1)*.95)],
  'load_median_ms':statistics.median(loads),'rows':rows}
 results.append(result)
 print(model['file'],model['bytes'],'bytes',result['correct'],'/',len(rows),'P50',round(result['p50_ms'],2),'ms',flush=True)
output='full-model-comparison.json' if args.full else 'large-model-comparison.json' if args.large else 'small-model-comparison.json'
(ROOT/'build/model-evaluation'/output).write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding='utf-8')
