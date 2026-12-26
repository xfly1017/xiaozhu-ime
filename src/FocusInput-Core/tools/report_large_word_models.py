"""Report model size and holdout differences without changing product resources."""
import hashlib,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
models=json.loads((ROOT/'build/model-evaluation/large-model-comparison.json').read_text(encoding='utf-8'))
memory={r['file']:r['peak_rss_bytes'] for r in json.loads((ROOT/'build/model-evaluation/large-model-memory.json').read_text(encoding='utf-8'))}
lines=['# 中等体积统计模型对照（2026-10-30）','',
 '用户允许几十至约一百 MB 的本地模型，暂不考虑几百 MB。Qwen 不参与本轮。本表记录离线评估；后续部署状态见 `word-model-rollout-2026-10-30.md`。',
 '模型来自同一词级 ARPA，词表、解码器和裁剪排序规则相同，只增加保留的 n-gram 数。保留“有界词图＋词级概率回退”结构；本轮没有启用纠错。','',
 '| 模型 MB | 原 52 项首选 | 新 32 项首选 | 新 32 项前五 | P50 / ms | P95 / ms | 加载中位数 / ms | 峰值 RSS / MiB |',
 '| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
for model in models:
 old=[r for r in model['rows'] if not r['id'].startswith('h')];new=[r for r in model['rows'] if r['id'].startswith('h')]
 lines.append(f"| {model['bytes']/1000000:.1f} | {sum(r['correct'] for r in old)}/52 | {sum(r['correct'] for r in new)}/32 | {sum(r['top5_correct'] for r in new)}/32 | {model['p50_ms']:.2f} | {model['p95_ms']:.2f} | {model['load_median_ms']:.0f} | {memory[model['file']]/1024**2:.1f} |")
lines+=['', '## 与 22.6 MB 的逐项变化','']
baseline={r['id']:r for r in models[0]['rows']}
for model in models[1:]:
 lines += [f"### {model['bytes']/1000000:.1f} MB",'']
 differences=[f"- {r['id']} {r['context']}＋{r['pinyin']}：{baseline[r['id']]['actual']} → {r['actual']}" for r in model['rows'] if baseline[r['id']]['actual']!=r['actual']]
 lines += differences or ['首选无变化。']
 lines += ['']
lines+=['## 解释边界','',
 '- 新样本在本轮第一次运行前固定；没有按结果改目标或模型参数。样本仍由人工构造，不代表真实用户日常准确率，也不是原版 libime 引擎的公开评测。',
 '- 原 52 项包含 8 个错拼和 4 个短码；此处无纠错，不能把全部失败归咎于模型概率。',
 '- 时延为桌面 C++ 探针预热查询的样本间分布，未做重复压力测试；微小差异不应认定为显著。',
 '- 内存为 Windows 新进程采样的峰值工作集，包括核心、词典和语言模型，不等于模型文件体积。Android JNI 的加载瞬时内存及后台回收尚未测量。',
 '- 本轮只对比同源模型裁剪规模，不证明增加同类 n-gram 以外的数据或采用其他评分算法没有收益。',
 '', '样本 SHA-256：`'+hashlib.sha256((ROOT/'data/model_eval_holdout.json').read_bytes()).hexdigest()+'`。']
output=ROOT/'docs/medium-model-evaluation-2026-10-30.md';output.write_text('\n'.join(lines)+'\n',encoding='utf-8')
print('\n'.join(lines[:14]));print(output)
