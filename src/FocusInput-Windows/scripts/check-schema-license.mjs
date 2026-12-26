//!/usr/bin/env bash
// scripts/check-schema-license.mjs — schema 许可证合规闸门
//
// 目的：防止误引入 LGPL 的 rime-prelude 预设（见 docs/LICENSE_AUDIT.md 风险 R1）。
// rime-prelude 是所有 Rime 教程的默认配置来源，抄顺手就会把 LGPL-3.0 带进闭源产品。
//
// 用法：
//   node scripts/check-schema-license.mjs [schema目录，默认 resources/schema]
//
// 退出码：0 通过；1 发现违规。

import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join, extname } from 'node:path';

const targetDir = process.argv[2] ?? join(process.cwd(), 'resources', 'schema');

// 禁止出现的引用（会引入 LGPL-3.0 的 rime-prelude）
const FORBIDDEN = [
  { pattern: /import_preset\s*:\s*default/i, why: 'import_preset: default 会加载 rime-prelude（LGPL-3.0）' },
  { pattern: /__include\s*:\s*[\w-]*rime-prelude/i, why: '__include 指向 rime-prelude（LGPL-3.0）' },
  { pattern: /rime-prelude/i, why: '直接引用 rime-prelude（LGPL-3.0）' },
  { pattern: /rime-essay/i, why: 'rime-essay 为 LGPL-3.0' },
  { pattern: /rime-luna-pinyin/i, why: 'rime-luna-pinyin 为 LGPL-3.0' },
  { pattern: /rime-ice/i, why: 'rime-ice 为 GPL-3.0' },
];

function walk(dir) {
  const out = [];
  let entries;
  try {
    entries = readdirSync(dir);
  } catch {
    return out;
  }
  for (const name of entries) {
    const p = join(dir, name);
    const st = statSync(p);
    if (st.isDirectory()) out.push(...walk(p));
    else if (['.yaml', '.yml'].includes(extname(name))) out.push(p);
  }
  return out;
}

const files = walk(targetDir);

if (files.length === 0) {
  console.log(`[schema-license] ${targetDir} 下暂无 schema 文件，跳过。`);
  console.log('[schema-license] 提醒：schema 必须自建，禁止 import rime-prelude。');
  process.exit(0);
}

// 只检查**生效配置**，忽略注释行。
// 否则「在注释里说明为什么不 import rime-prelude」这种合规注释会被误判，
// 久而久之大家就不写注释了 —— 这与闸门的目的相反。
const stripComments = (text) =>
  text
    .split(/\r?\n/)
    .map((line) => {
      // 去掉行内 # 注释（schema 不用 # 作为字符串内字符，此处足够）
      const idx = line.indexOf('#');
      return idx >= 0 ? line.slice(0, idx) : line;
    })
    .filter((line) => line.trim().length > 0);

let violations = 0;
for (const f of files) {
  const raw = readFileSync(f, 'utf8');
  const rawLines = raw.split(/\r?\n/);
  const effective = stripComments(raw);

  for (const rule of FORBIDDEN) {
    effective.forEach((line) => {
      if (rule.pattern.test(line)) {
        violations++;
        // 定位回原文行号，便于排查
        const lineNo = rawLines.findIndex((l) => l.trim() === line.trim()) + 1;
        console.error(`[违规] ${f}:${lineNo}`);
        console.error(`        ${rule.why}`);
        console.error(`        内容: ${line.trim()}`);
      }
    });
  }
}

if (violations > 0) {
  console.error('');
  console.error(`[schema-license] 失败：发现 ${violations} 处违规。`);
  console.error('详见 docs/LICENSE_AUDIT.md 风险 R1 —— LGPL-3.0 会影响闭源商业分发。');
  process.exit(1);
}

console.log(`[schema-license] 通过：检查 ${files.length} 个 schema 文件，未发现 LGPL/GPL 引用。`);