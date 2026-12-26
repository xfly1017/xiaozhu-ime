"""Write a reviewable report from the fixed local model comparison."""
import collections,json,statistics
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];OUT=ROOT/'build/model-evaluation'
rows=[json.loads(line) for line in (OUT/'qwen-results.jsonl').read_text(encoding='utf-8').splitlines()]
meta=json.loads((OUT/'metadata.json').read_text(encoding='utf-8'))
all_swaps=(OUT/'qwen-results-all-swaps.jsonl').exists()
if all_swaps:
 expanded={r['id']:r for r in [json.loads(line) for line in (OUT/'qwen-results-all-swaps.jsonl').read_text(encoding='utf-8').splitlines()]}
 if len(expanded)!=len(rows):raise ValueError('all-input correction evaluation is incomplete')
 for row in rows:
  for key in ['corrected_hybrid','corrected_hybrid_ms','corrected_hybrid_mean','correction_scores','correction_search_ms','correction_pool','variant_count']:
   row[key]=expanded[row['id']][key]
def normalize(text):return text.strip().rstrip('。！？!?').strip('“”"')
def correct(row,key):return normalize(row[key]) in row['expected']
def percentile(values,q):
 values=sorted(values);return values[min(len(values)-1,int((len(values)-1)*q))]
modes=[('统计模型','statistical',lambda r:r['stat_ms']),
 ('Qwen 单独转换','qwen',lambda r:r['qwen_ms']),
 ('统计候选＋Qwen','hybrid',lambda r:r['hybrid_ms']+r['stat_ms']),
 ('换序候选＋Qwen','corrected_hybrid',lambda r:r['corrected_hybrid_ms'])]
lines=['# 本地输入模型对照测试','',
 '日期：2026-10-29。52 个预先固定的人工样本，空学习；不是通用输入准确率统计。',
 f"设备：{meta['device']}；PyTorch {meta['torch']}；{meta['dtype']}；线程数 {meta['threads']}。",
 f"Qwen 版本：`{meta['model_revision']}`。Qwen 没有进行微调。",
 '', '| 方案 | 首选命中 | 单次 P50 / ms | 单次 P95 / ms |', '| --- | ---: | ---: | ---: |']
summary={}
for label,key,timing in modes:
 values=[timing(r) for r in rows]
 stats={'correct':sum(correct(r,key) for r in rows),'count':len(rows),
  'p50_ms':round(statistics.median(values),2),'p95_ms':round(percentile(values,.95),2)}
 summary[key]=stats
 lines.append(f"| {label} | {stats['correct']}/{len(rows)} | {stats['p50_ms']} | {stats['p95_ms']} |")
lines+=['','## 分组命中','', '| 分组 | 样本数 | 统计 | Qwen | 组合 | 换序＋组合 |', '| --- | ---: | ---: | ---: | ---: | ---: |']
for group in dict.fromkeys(r['group'] for r in rows):
 subset=[r for r in rows if r['group']==group]
 lines.append('| '+group+' | '+str(len(subset))+' | '+' | '.join(str(sum(correct(r,key) for r in subset)) for _,key,_ in modes)+' |')
raw_recall=sum(any(word in r['raw_pool'] for word in r['expected']) for r in rows)
correction_recall=sum(any(word in r['correction_pool'] for word in r['expected']) for r in rows)
improved=[r['id'] for r in rows if not correct(r,'statistical') and correct(r,'hybrid')]
regressed=[r['id'] for r in rows if correct(r,'statistical') and not correct(r,'hybrid')]
lines+=['','## 覆盖与资源','',
 f'- 原始完整候选池覆盖 {raw_recall}/{len(rows)}；换序扩展后覆盖 {correction_recall}/{len(rows)}。',
 f'- 组合相对统计模型改善：{improved}；退化：{regressed}。',
 f"- 统计进程峰值 RSS 中位数：{statistics.median(r['stat_peak_rss_bytes'] for r in rows)/1024**2:.1f} MiB。",
 f"- Qwen 进程峰值 RSS：{meta['peak_process_rss_bytes']/1024**2:.1f} MiB（生成与重排共用进程，不是各模式独立峰值）。",
 f"- Qwen 权重与配置磁盘占用：{meta['model_disk_bytes']/1024**2:.1f} MiB；模型加载 {meta['model_load_ms']:.0f} ms。",
 f"- CUDA 分配峰值：{meta['peak_gpu_allocated_bytes']/1024**2:.1f} MiB。",
 '', '## 方法与限制','',
 '- 统计方案是自有共享解码器＋从 libime ARPA 裁剪的约 22.6 MB 词级模型，不能称为原版 libime 引擎的准确率。',
 '- Qwen 单独转换使用固定六例 few-shot 提示、贪心生成，最多 32 个新 token。Base 模型不是指令微调输入法；单一提示不代表其可达到的最佳效果。',
 '- 组合使用统计探针的前十项候选，筛除剩余拼音非空及无法完整匹配全拼的补全项。缩写组沿用核心候选。未人为注入目标答案。',
 '- 重排主结果为 P(候选文字 | 已选前文) 的 token 对数概率之和；同时保存均值版本，检查长度偏好，但不按测试标签选参。',
 ('- 换序扩展对全部 52 个输入执行同一规则，包含正常拼音误纠检查；其中有一例插入错误，用于展示一次换序的边界。直接生成及原始重排复用第一轮结果，不重复推理。' if all_swaps else '- 换序扩展只为 typo 组枚举一次相邻字母交换，因此该项依赖已知错拼标签，尚未验证正常拼音误纠。'),
 '- 时延是模型预热后的实测调用，统计时延不包含每次进程加载；组合时延加上统计搜索。Qwen 没有复用提示的跨请求 KV cache，尚未量化或做专门推理优化。',
 '- 每样本一次确定性推理，P95 是样本间分布，不是重复压测的尾延迟。线程调度、样本长度和候选池大小均会影响时延。',
 '- 未在手机运行；CPU/GPU、量化格式与实际客户端均不可直接套用本结果。当前输入法安装和词库不变。',
 '', '## 逐项结果','', '| ID | 前文 | 拼音 | 预期 | 统计 | Qwen | 组合 | 换序＋组合 |', '| --- | --- | --- | --- | --- | --- | --- | --- |']
for r in rows:
 def cell(text):return text.replace('|','／').replace('\n',' ')
 lines.append('| '+' | '.join(map(cell,[r['id'],r['context'],r['code'],'／'.join(r['expected']),r['statistical'],r['qwen'],r['hybrid'],r['corrected_hybrid']]))+' |')
gated=sum(correct(r,'hybrid' if r['context'] else 'statistical') for r in rows)
stat_correction_path=OUT/'statistical-correction.json'
if stat_correction_path.exists():
 stat_correction={r['id']:r for r in json.loads(stat_correction_path.read_text(encoding='utf-8'))}
 with_prior=sum(stat_correction[r['id']]['selected'] in r['expected'] for r in rows)
 without_prior=sum(stat_correction[r['id']]['selected_no_prior'] in r['expected'] for r in rows)
 typo=[r for r in rows if r['group']=='typo']
 typo_hits=sum(stat_correction[r['id']]['selected'] in r['expected'] for r in typo)
 lines+=['','## 隔离换序搜索与神经模型的收益','',
  f'同一换序候选池，仅使用裁剪词级模型的条件概率评分，命中 {without_prior}/{len(rows)}；加入固定 -1.5 log10 的一次编辑代价后，命中 {with_prior}/{len(rows)}。错拼组命中 {typo_hits}/{len(typo)}。',
  '该对照不使用 Qwen，也未人为加入正确答案。评分用 Python 参考实现重新分词，非产品 C++ 纠错链路，其耗时不与表中 C++ 查询时延直接比较。',
  '因此不能将换序后恢复目标词归功于大模型。统计纠错仍在无前文短码上出现目标偏离，不能据本组结果直接全量启用。']
lines+=['','## 探索性启用策略','',
 f'事后检查“仅在有已选前文时用 Qwen，否则保留统计首选”的简单策略，命中 {gated}/{len(rows)}。该规则根据本轮现象提出，不是独立留出验证，不应据此直接上线。',
 '正常拼音和错误拼音的自动识别、候选置信度、编辑代价和安全回退仍需独立样本验证。']
(OUT/'report.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
(ROOT/'docs/model-evaluation-2026-10-29.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
(OUT/'summary.json').write_text(json.dumps({'modes':summary,'raw_recall':raw_recall,'correction_recall':correction_recall,'improved':improved,'regressed':regressed},ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(summary,ensure_ascii=False,indent=2))
print('Report:',OUT/'report.md')
