import ctypes as c
import sys
from pathlib import Path

out,stage=Path(sys.argv[1]),sys.argv[2]
lib=c.CDLL(str(out/'trial.dll'))
lib.probe.restype=c.c_char_p
def step(key):
    result=lib.probe(key,bytes(out/'user')).decode()
    assert not result.startswith('!'),result
    rows=result.split('\n')
    if len(rows)>2:
        rows[2],_,display=rows[2].partition('\t')
        assert not any(c.isdigit() for c in display), (rows[2], display)
        assert len(display.replace(' ', '')) == len(rows[2].replace("'", '').replace(' ', '')), (rows[2], display)
        if rows[2]=="yin'94664": assert display=='yin zhong',display
        if rows[1]=='殷': assert display=='zhong',display
        if rows[2]=='64426': assert display=='ni hao',display
        if rows[4]=='中心' and rows[2]=='946946': assert display=='zho xin',display
    return rows

try:
    step(0)
    for key in '999999999999':
        step(int(key))
    step(0)
    for key in '64426':
        step(int(key))
    step(0)
    for key in '94694664':
        rows=step(int(key))
    words=rows[4:]
    print(stage,words[:5],flush=True)
    if stage=='restart':
        assert '殷重' in words[:24]
    else:
        assert '殷重' not in words
        rows=step(100+rows[3].split().index('yin'))
        if stage=='reject':
            rows=step(1)
            assert rows[2]=='94694664'
            rows=step(100+rows[3].split().index('yin'))
            rows=step(20)
        tail=step(1000+rows[4:].index('殷'))
        assert tail[1:3]==['殷','94664']
        rows=step(1)
        assert rows[1:3]==['',"yin'94664"],rows[:3]
        if stage=='reject':
            rows=step(1)
            assert rows[2]=='94694664',rows[:3]
            rows=step(100+rows[3].split().index('yin'))
        tail=step(1000+rows[4:].index('殷'))
        assert step(1000+tail[4:].index('重'))[0]=='殷重'
        if stage=='learn':
            assert step(23)[0]=='殷重\tyin zhong'
        else:
            assert step(22)[0]=='0'
finally:
    lib.finish()
