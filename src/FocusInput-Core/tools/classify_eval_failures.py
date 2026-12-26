"""Describe known test failures without treating this small set as general accuracy."""
import collections,json
from pathlib import Path
root=Path(__file__).resolve().parents[1]
rows=json.loads((root/'build/model-evaluation/prepared.json').read_text(encoding='utf-8'))
words=set()
for name in ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']:
 text=(root.parent/'Zhu-IME/app/src/main/assets/ime'/name).read_text(encoding='utf-8')
 words.update(line.split('\t')[0] for line in text.split('...\n',1)[1].splitlines())
counts=collections.Counter()
for row in rows:
 if row['statistical'] in row['expected']:continue
 if row['group']=='typo':category='错拼：当前正常路径无纠错'
 elif row['group']=='abbreviation':category='短码：无上下文目标歧义'
 elif any(w in row['raw_pool'] for w in row['expected']):category='目标在完整候选池，排序不佳'
 elif any(w in words for w in row['expected']):category='已有词条但未进入前十完整候选池'
 else:category='目标不在前十完整候选池且无整词条，待区分缺词与搜索'
 counts[category]+=1
 print(row['id'],category,':',row['statistical'],'=>',row['expected'])
print(dict(counts))
print('non-typo/non-abbreviation:',sum(r['statistical'] in r['expected'] for r in rows if r['group'] not in ['typo','abbreviation']), '/',sum(r['group'] not in ['typo','abbreviation'] for r in rows))
