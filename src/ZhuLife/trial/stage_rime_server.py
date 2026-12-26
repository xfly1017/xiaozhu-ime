"""Add only Rime learning to a supplied server snapshot, never edit it in place."""
import ast
from pathlib import Path
import sys


def stage(source):
    if 'rime_learning' in source or 'RIME_RE' in source:
        raise ValueError('Rime endpoint already present')
    lines = source.splitlines(keepends=True)
    blocks = []
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, (ast.FunctionDef,ast.AsyncFunctionDef)) and node.name in (
                'mature_learning','put_mature_learning'):
            blocks.append((node.lineno-1,node.end_lineno))
    if len(blocks)!=3:
        raise ValueError('Unexpected mature endpoint layout')
    first, second, handler = sorted(blocks)
    if ''.join(lines[first[1]:second[0]]).strip():
        raise ValueError('Non-adjacent storage methods')
    blocks = [(first[0],second[1]),handler]
    for marker in ('MATURE_RE = re.compile(', 'app.router.add_get("/ime/sync/v1/mature-learning"'):
        index, = [i for i,line in enumerate(lines) if line.strip().startswith(marker)]
        if marker.startswith('app.'):
            if not lines[index+1].strip().startswith('app.router.add_put("/ime/sync/v1/mature-learning"'):
                raise ValueError('Non-adjacent routes')
            blocks.append((index,index+2))
        else:
            blocks.append((index,index+1))
    start, = [i for i,line in enumerate(lines) if 'CREATE TABLE IF NOT EXISTS mature_learning (' in line]
    end = next(i+1 for i in range(start,len(lines)) if ';' in lines[i])
    if end-start>8:
        raise ValueError('Unexpected database schema')
    blocks.append((start,end))
    for begin,end in sorted(blocks, reverse=True):
        chunk = ''.join(lines[begin:end])
        if 'mature' not in chunk:
            raise ValueError('Unexpected block')
        lines.insert(end, chunk.replace('mature','rime').replace('MATURE','RIME'))
    result = ''.join(lines)
    compile(result,'ime_sync.py','exec')
    return result


if __name__=='__main__':
    source, target = map(Path,sys.argv[1:])
    result = stage(source.read_bytes().decode('utf8'))
    with target.open('xb') as stream:
        stream.write(result.encode('utf8'))
