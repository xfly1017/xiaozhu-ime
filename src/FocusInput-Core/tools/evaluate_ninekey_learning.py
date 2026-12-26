"""Independent short-word learning to longer-input checks, using disposable profiles."""
import json
from pathlib import Path
import tempfile
from evaluate_ninekey import Native, KEYS, OUT, BASE

cases=[('shi xiong','师兄','shi xiong hao','师兄好'),
       ('zhang san','张三','zhang san lai le','张三来了'),
       ('yin hang','银行','yin hang kai men','银行开门'),
       ('chong qing','重庆','chong qing tian qi','重庆天气'),
       ('li xiao ming','李小明','li xiao ming lai le','李小明来了'),
       ('wen jian','文件','wen jian bao cun','文件保存'),
       ('deng dai','等待','deng dai jie guo','等待结果'),
       ('wang luo','网络','wang luo lian jie','网络连接')]

def code(pinyin): return pinyin.replace(' ','').translate(KEYS)
def rank(result,target):
    return next((i+1 for i,c in enumerate(result['candidates']) if c['word']==target),None)

rows=[]
for short,word,long,target in cases:
    native=Native()
    with tempfile.TemporaryDirectory(prefix='ninekey-learning-eval-') as user:
        try:
            before=native.query(code(long))
            trained=0
            for _ in range(5):
                result=native.query(code(short))
                index=next((i for i,c in enumerate(result['candidates']) if c['word']==word and c['end']==len(code(short))),None)
                if index is None: break
                if not native.f['select'](native.s,index,native.f['generation'](native.s)): raise RuntimeError('select failed')
                if not native.f['ack_commit'](native.s,1): raise RuntimeError('commit failed')
                trained+=1
            if not native.f['save'](native.s,user.encode()): raise RuntimeError('save failed')
            native.close()
            native=Native()
            native.f['destroy'](native.s)
            native.s=native.f['create'](str(BASE/'native-data/sc.dict').encode(),str(BASE/'native-data/zh_CN.lm').encode(),user.encode())
            if not native.s: raise RuntimeError('reload failed')
            after=native.query(code(long))
            short_after=native.query(code(short))
            rows.append({'short':word,'target':target,'trained':trained,
                         'before_rank':rank(before,target),'after_rank':rank(after,target),
                         'before_top':before['candidates'][0]['word'],'after_top':after['candidates'][0]['word'],
                         'after_preedit':after['preedit'],'short_rank_after_reload':rank(short_after,word)})
        finally: native.close()
report={'rows':rows,'short_top1_after_reload':sum(r['short_rank_after_reload']==1 for r in rows),
        'extension_top1_after_reload':sum(r['after_rank']==1 for r in rows),
        'count':len(rows),'scope':'synthetic isolated users; rank within first 48; no cross-device or private learning'}
(OUT/'learning-evaluation.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=True,indent=2))
