"""Compose previously absent names from explicit character choices, then reload."""
import json
import tempfile
from evaluate_ninekey import Native,BASE,OUT,KEYS
cases=[('li xiao ming','李小明'),('zhang xiao lin','张晓林'),('chen yu ning','陈雨宁')]
rows=[]
for spelling,target in cases:
    native=Native()
    with tempfile.TemporaryDirectory(prefix='ninekey-segment-learning-') as user:
        try:
            raw=spelling.replace(' ','').translate(KEYS)
            before=native.query(raw);trained=0;failure=None;indices=[]
            for _ in range(5):
                native.query(spelling.replace(' ',"'"))
                for character in target:
                    index=next((i for i in range(native.f['count'](native.s)) if native.read('text',3,i)==character),None)
                    if index is None:failure='character candidate unavailable: '+character;break
                    if trained==0:indices.append(index)
                    if not native.f['select'](native.s,index,native.f['generation'](native.s)):raise RuntimeError('selection rejected')
                if failure:break
                if native.text(2)!=target:raise RuntimeError('selected sentence mismatch')
                if not native.f['ack_commit'](native.s,1):raise RuntimeError('commit rejected')
                trained+=1
            if not native.f['save'](native.s,user.encode()):raise RuntimeError('save failed')
            native.close();native=Native();native.f['destroy'](native.s)
            native.s=native.f['create'](str(BASE/'native-data/sc.dict').encode(),str(BASE/'native-data/zh_CN.lm').encode(),user.encode())
            if not native.s:raise RuntimeError('reload failed')
            after=native.query(raw)
            rank=next((i+1 for i,c in enumerate(after['candidates']) if c['word']==target),None)
            rows.append({'target':target,'trained':trained,'failure':failure,'after_rank':rank,'selection_indices':indices,
                         'before_top':before['candidates'][0]['word'],'after_top':after['candidates'][0]['word']})
        finally:native.close()
(OUT/'segment-learning.json').write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(rows,ensure_ascii=True,indent=2))
raise SystemExit(0 if all(row['trained']==5 and row['after_rank']==1 for row in rows) else 1)
