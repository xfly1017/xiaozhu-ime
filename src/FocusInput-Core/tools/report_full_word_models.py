"""Report the unpruned-model experiment, including actual ZIP compression."""
import json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
models=json.loads((ROOT/'build/model-evaluation/full-model-comparison.json').read_text(encoding='utf-8'))
memory={r['file']:r['peak_rss_bytes'] for r in json.loads((ROOT/'build/model-evaluation/full-model-memory.json').read_text(encoding='utf-8'))}
lines=['# 200 MB 以内的完整词级模型对照（2026-10-30）','',
 '用户授权评估 200 MB 内的模型。本轮继续使用相同 ARPA 来源、同一解码器与固定 84 项样本，只移除原先的概率筛选及词表限制。没有修改已安装的 42.6 MB 版本或源资源；不启用纠错、Qwen 或云端 API。','',
 '| 配置 | 原始 MB | ZIP 压缩条目 MB | 首选 /84 | 前五 /84 | P50 /ms | P95 /ms | 加载 /ms | 峰值 RSS /MiB |',
 '| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
labels={'word-model-43mb.bin':'当前测试版','word-model-unpruned-vocab.bin':'当前词表、不筛概率','word-model-full.bin':'完整源词汇及搭配'}
for m in models:
 lines.append(f"| {labels[m['file']]} | {m['bytes']/1e6:.2f} | {m['zip_entry_bytes']/1e6:.2f} | {m['correct']} | {sum(r['top5_correct'] for r in m['rows'])} | {m['p50_ms']:.2f} | {m['p95_ms']:.2f} | {m['load_median_ms']:.0f} | {memory[m['file']]/1024**2:.1f} |")
baseline={r['id']:r for r in models[0]['rows']}
for model in models[1:]:
 improved=[r['id'] for r in model['rows'] if r['correct'] and not baseline[r['id']]['correct']]
 regressed=[r['id'] for r in model['rows'] if not r['correct'] and baseline[r['id']]['correct']]
 lines+=['',f"## {labels[model['file']]}",'',f'改善：{improved}；退化：{regressed}。','']
 for row in model['rows']:
  if row['actual']!=baseline[row['id']]['actual']:
   lines.append(f"- {row['id']} {row['context']}＋{row['pinyin']}：{baseline[row['id']]['actual']} → {row['actual']}")
lines+=['','## 限制与体积解释','',
 '- ZIP 使用 Python ZIP_DEFLATED、level 6，条目名 word-model.bin；实测压缩资源不等同最终签名 APK 的精确净增量。当前 APK 的模型条目曾实测约 21.8 MB，可与本轮基线 ZIP 值核对压缩器差异。',
 '- 压缩只减少传输／安装包文件，核心读取后仍需要展开的词表和 n-gram 索引；RSS 为独立 Windows 核心进程，不是 Android 加载峰值。Android JNI 当前经字节数组加载，更大模型的瞬时复制成本未在本轮测量。',
 '- 这份约 196 MB ARPA 的全部内容转换后已有确定上限；不会通过重复记录、填充字节把模型凑到 200 MB。再换其他数据源属于不同实验。',
 '- 84 项为人工回归与留出样本，现已重复评测，不可当作新的独立测试集或通用准确率。原集含 8 项错拼，本轮没有纠错。',
 '- 单轮桌面时延的小幅差异不能视为统计显著；没有修改搜索宽度、个人学习或候选权重来迎合某个模型。']
output=ROOT/'docs/full-model-evaluation-2026-10-30.md';output.write_text('\n'.join(lines)+'\n',encoding='utf-8')
print('\n'.join(lines[:12]));print(output)
