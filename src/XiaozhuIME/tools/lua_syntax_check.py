"""轻量 Lua 语法自检：检查括号/引号/块关键字配对。
沙箱无 lua 解释器时的兜底检查，不能替代真实 lua 解析，但能抓低级错误。
"""
import sys
import re

# 去掉注释与字符串后做括号配对检查
def strip_lua(src):
    out = []
    i = 0
    n = len(src)
    while i < n:
        c = src[i]
        if c == '-' and i + 1 < n and src[i + 1] == '-':
            if i + 2 < n and src[i + 2] == '[':
                m = re.match(r'\[(=*)\[', src[i + 2:])
                if m:
                    eq = m.group(1)
                    end = src.find(']' + eq + ']', i + 2 + len(m.group(0)))
                    i = n if end < 0 else end + len(eq) + 2
                    continue
            j = src.find('\n', i)
            i = n if j < 0 else j + 1
            continue
        if c in ('"', "'"):
            q = c
            i += 1
            while i < n:
                if src[i] == '\\':
                    i += 2
                    continue
                if src[i] == q:
                    i += 1
                    break
                i += 1
            out.append(' ')
            continue
        if c == '[' and i + 1 < n and src[i + 1] in '[=':
            m = re.match(r'\[(=*)\[', src[i:])
            if m:
                eq = m.group(1)
                end = src.find(']' + eq + ']', i + len(m.group(0)))
                i = n if end < 0 else end + len(eq) + 2
                out.append(' ')
                continue
        out.append(c)
        i += 1
    return ''.join(out)


def check(path):
    src = open(path, encoding='utf-8').read()
    code = strip_lua(src)
    pairs = {')': '(', ']': '[', '}': '{'}
    stack = []
    for idx, ch in enumerate(code):
        if ch in '([{':
            stack.append((ch, idx))
        elif ch in ')]}':
            if not stack or stack[-1][0] != pairs[ch]:
                return f'FAIL {path}: 括号不匹配 at char {idx} ({ch})'
            stack.pop()
    if stack:
        return f'FAIL {path}: 未闭合括号 {stack[-1]}'
    # 块关键字配平（粗略）：for/while 的 do 属于同一块，不单独计数；
    # 独立 do...end 块在本项目中不使用，故 open 只算 function/if/for/while。
    opens = len(re.findall(r'\bfunction\b|\bif\b|\bfor\b|\bwhile\b', code))
    closes = len(re.findall(r'\bend\b', code))
    if opens != closes:
        return f'FAIL {path}: 块关键字不平衡 opens={opens} ends={closes}'
    return f'OK {path}'


if __name__ == '__main__':
    failed = False
    for p in sys.argv[1:]:
        r = check(p)
        print(r)
        if r.startswith('FAIL'):
            failed = True
    sys.exit(1 if failed else 0)
