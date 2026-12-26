"""Real-model checks for full input and selected-prefix context on both encodings."""
import os,subprocess
from pathlib import Path
root=Path(__file__).resolve().parents[1];assets=root.parent/'Zhu-IME/app/src/main/assets/ime'
env=os.environ.copy();env.pop('FOCUS_INPUT_CONTEXT',None)
env['FOCUS_CONTEXT_MODEL']=str(assets/'word-model.bin')
mapping=str.maketrans('abcdefghijklmnopqrstuvwxyz','22233344455566677778889999')
cases=[('', 'juliyoudianyuan','距离有点远'),('距离','youdianyuan','有点远'),
 ('附近','youdianyuan','有电源'),('','fujinyoudianyuan','附近有电源'),
 ('','yimuliaoran','一目了然'),('','fanghuanyuweiran','防患于未然'),
 ('','zhejianshiqingbutaikekao','这件事情不太可靠')]
for context,code,expected in cases:
 env['FOCUS_INPUT_CONTEXT_HEX']=context.encode('utf-8').hex()
 result=subprocess.run([str(root/'build-word-lm/Release/focus_core_probe.exe'),*[str(assets/name) for name in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']],code,code.translate(mapping)],env=env,capture_output=True,encoding='utf-8',check=True)
 for line in result.stdout.splitlines():
  fields=line.split('\t')
  if fields[1]!=expected:raise AssertionError(f'{context}+{fields[0]}: {fields[1]} != {expected}')
 print('PASS',context,code,expected)
