"""Run corrected, isolated versions of the existing decoder ablation experiments."""
import hashlib
import json
import runpy
import sys
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/system-review-20261101'
OUT.mkdir(parents=True, exist_ok=True)
source = (ROOT / 'tools/experiment_decoder_ranking.py').read_text(encoding='utf-8')
source = source.replace("ROOT = Path(__file__).resolve().parents[1]", f"ROOT = Path({str(ROOT)!r})")
source = source.replace("ROOT / 'build/decoder-mature-experiment'", f"Path({str(OUT)!r})")
source = source.replace("env['FOCUS_CONTEXT_MODEL']=", "env.pop('FOCUS_CONTEXT_MODEL',None);env['FOCUS_WORD_MODEL']=")
source = source.replace("for case in cases + holdout + examples", "for case in cases + holdout + examples + review")
review = [
    ('biijaoqiang', ['比较强']), ('bijiaoqiang', ['比较强']),
    ('zhinengjiuzheng', ['智能纠正', '只能纠正']),
    ('buzhaojigaidaima', ['不着急改代码']), ('appshang', ['app上']),
    ('gaidaima', ['改代码', '该代码']), ('youshisha', ['又是啥', '有事啥']),
]
source = source.replace('groups = collections.defaultdict(list)',
    'review = ' + repr([dict(id='review-'+c, context='', pinyin=c, expected=e) for c,e in review]) +
    '\ngroups = collections.defaultdict(list)')
# Print every returned item (query limit remains 48), not only the first ten.
source = source.replace("shutil.copy2(ROOT/'CMakeLists.txt',source/'CMakeLists.txt')",
    "shutil.copy2(ROOT/'CMakeLists.txt',source/'CMakeLists.txt')\n"
    "    probe = source/'tests/focus_core_probe.cpp'\n"
    "    probe.write_text(probe.read_text(encoding='utf-8').replace('i < 10', 'i < candidates.size()'), encoding='utf-8')")
source = source.replace("sample=[r for r in rows if not r['id'].startswith('example-')]",
    "sample=[r for r in rows if not r['id'].startswith(('example-','review-'))]")
source = source.replace("'actual':words[0] if words else '',", "'actual':words[0] if words else '', 'pool':words,")
source = source.replace("if r['id'].startswith('example-'):", "if r['id'].startswith(('example-','review-')):")
assets = ROOT.parent / 'Zhu-IME/app/src/main/assets/ime'
paths = list((ROOT/'src').glob('*')) + list((ROOT/'include').glob('*')) + [
    assets/n for n in ['word-model.bin','aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']]
manifest = {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths if p.is_file()}
(OUT/'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
(OUT/'runner.py').write_text(source, encoding='utf-8')
sys.argv = [str(OUT/'runner.py'), '--mature']
runpy.run_path(str(OUT/'runner.py'), run_name='__main__')

def collect_review():
    results = json.loads((OUT/'results.json').read_text(encoding='utf-8'))
    env = dict(os.environ, FOCUS_WORD_MODEL=str(assets/'word-model.bin'))
    for name in ['FOCUS_CONTEXT_MODEL', 'FOCUS_INPUT_CONTEXT', 'FOCUS_INPUT_CONTEXT_HEX']:
        env.pop(name, None)
    for result in results:
        command = [str(OUT/result['variant']/'build/Release/focus_core_probe.exe')]
        command += [str(assets/n) for n in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']]
        run = subprocess.run(command+['--details']+[c for c,e in review], env=env,
                             capture_output=True, text=True, encoding='utf-8', check=True)
        actual = {}
        for line in run.stdout.splitlines():
            fields = line.split('\t')
            actual[fields[0]] = [dict(zip(['word','suffix','label'],
                bytes.fromhex(v).decode('utf-8').split('\0'))) for v in fields[1:]]
        result['review_details'] = actual
    (OUT/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding='utf-8')

collect_review()
