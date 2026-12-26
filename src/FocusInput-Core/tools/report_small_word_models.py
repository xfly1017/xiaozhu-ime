"""Record the measured alternatives after discontinuing the Qwen packaging route."""
import json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
results=json.loads((ROOT/'build/model-evaluation/small-model-comparison.json').read_text(encoding='utf-8'))
baseline={r['id']:r for r in results[0]['rows']}
lines=['# 轻量输入模型体积对照（2026-10-29）','',
 '用户已决定停止 Qwen 本地模型／增强包路线。Qwen 历史测试与本地评估文件保留，没有纳入产品安装包。本轮只生成独立统计模型进行对照，没有替换已安装输入法。','',
 '| 模型体积 / MB | 固定样本首选命中 | 查询 P50 / ms | 查询 P95 / ms | 加载中位数 / ms |',
 '| ---: | ---: | ---: | ---: | ---: |']
for model in results:
 lines.append(f"| {model['bytes']/1000000:.2f} | {model['correct']}/{model['total']} | {model['p50_ms']:.2f} | {model['p95_ms']:.2f} | {model['load_median_ms']:.0f} |")
lines+=['','同一 52 项手工样本、空学习、桌面 C++ 探针；不是通用准确率或手机延迟。时延未做重复压力测试，小幅差异不能判为显著。',
 '15.4 MB 与 22.6 MB 命中总数相同，仍需独立留出集、长句和两端实机验证，不能据此认定普遍无损。',
 '', '## 与 22.6 MB 基线的逐项差异','']
for model in results[1:]:
 changes=[f"{r['id']}：{baseline[r['id']]['actual']} → {r['actual']}" for r in model['rows'] if r['actual']!=baseline[r['id']]['actual']]
 lines += [f"### {model['bytes']/1000000:.2f} MB",'']
 lines += ['- '+change for change in changes] or ['无首选变化。']
 lines += ['']
lines+=['## 可行路线','',
 '本地词级统计模型承担即时输入；有限编辑距离和个人上下文学习改善错拼及排序。短码、英文、数字与已有正确输入必须保留误纠反例。',
 '云端豆包等模型可独立评估为用户触发或停顿后的候选重排；不携带本地神经模型权重，但有网络时延、调用费用和输入内容出端。当前未接入或调用任何云端模型。',
 '云端候选应绑定组合态版本，超时回退本地结果，不改动已上屏内容。正式服务密钥留在后端，客户端使用应用自己的鉴权。']
output=ROOT/'docs/small-model-alternatives-2026-10-29.md'
output.write_text('\n'.join(lines)+'\n',encoding='utf-8')
print(output)
for model in results:
 print(model['file'],[(r['id'],r['actual']) for r in model['rows'] if r['id'] in ['u01','u02','u03','u04']])
