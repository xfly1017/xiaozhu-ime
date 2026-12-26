"""Persist evaluation dependencies and artifact digests for reproducibility."""
import hashlib,json,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];OUT=ROOT/'build/model-evaluation'
freeze=subprocess.check_output([sys.executable,'-m','pip','freeze'],text=True,encoding='utf-8')
(OUT/'requirements.lock.txt').write_text(freeze,encoding='utf-8')
names=['build/word-model.bin','build-word-lm/Release/focus_core_probe.exe',
 'data/model_eval_cases.json','tools/prepare_model_eval.py','tools/run_qwen_model_eval.py',
 'tools/eval_statistical_correction.py']
digests={name:hashlib.file_digest((ROOT/name).open('rb'),'sha256').hexdigest() for name in names}
(OUT/'artifact-digests.json').write_text(json.dumps(digests,indent=2),encoding='utf-8')
print('Saved environment and',len(digests),'artifact digests')
