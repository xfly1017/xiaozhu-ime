"""Real-dictionary regression, empty learning, both full pinyin and T9."""
import argparse
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
T9 = str.maketrans('abcdefghijklmnopqrstuvwxyz', '22233344455566677778889999')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--probe', type=Path, default=ROOT/'build/Release/focus_core_probe.exe')
    args = parser.parse_args()
    assets = ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
    cases = []
    for line in (ROOT/'data/lexicon_regression.tsv').read_text(encoding='utf-8').splitlines():
        if not line or line.startswith('#'): continue
        word, code, rank = line.split('\t')
        cases.extend([(word,code,int(rank)), (word,code.translate(T9),int(rank))])
    failures = 0
    for model in [False, True]:
        env = os.environ.copy()
        env.pop('FOCUS_CONTEXT_MODEL', None)
        if model: env['FOCUS_CONTEXT_MODEL'] = str(assets/'context-trigrams.tsv')
        result = subprocess.run([str(args.probe), *[str(assets/name) for name in
            ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']],
            *dict.fromkeys(code for _,code,_ in cases)],
            capture_output=True, encoding='utf-8', env=env, check=True)
        actual = {parts[0]:parts[1:] for line in result.stdout.splitlines() if (parts:=line.split('\t'))}
        passed = 0
        for word,code,rank in cases:
            candidates = actual[code]
            if word not in candidates[:rank]:
                failures += 1
                print(f'FAIL model={model} {code} expected {word} top {rank}: {candidates}')
            else: passed += 1
        print(f'model={model}: {passed}/{len(cases)} target ranks passed, empty learning')
    if failures: raise SystemExit(1)

if __name__=='__main__': main()
