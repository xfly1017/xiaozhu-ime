"""Local account integration test using isolated native dictionaries."""
import asyncio
import os
from pathlib import Path
import subprocess
import sys
from aiohttp.test_utils import TestClient, TestServer
from rime_state import RimeState

out = Path(sys.argv[1]).resolve()
here = Path(__file__).resolve().parent
if out.parent != here.parent/'.artifacts' or not out.name.startswith('t9-'):
    raise ValueError('Expected isolated probe')
sys.path.insert(0,str(here.parents[1]/'Zhu-IME/server'))
from ime_sync import Store, create_app


def run(stage):
    subprocess.run([sys.executable,'-X','utf8',here/'check_sync.py',out,stage],cwd=out,check=True)


def exported(device,word,present):
    path = out/device/'sync'/device/'rime_ice.userdb.txt'
    for line in path.read_text('utf8').splitlines():
        if line.startswith('#'):
            continue
        reading,text,props = line.split('\t')
        if text==word and reading.strip()=='yin zhong':
            if (int(props.split()[0].removeprefix('c='))>0)==present:
                return reading.strip()
    raise AssertionError('Native export missing expected event')


def receive(device,doc,previous=None):
    # Only introduce missing active entries. No device frequency is transferred.
    dest = out/device/'sync/remote'
    dest.mkdir(parents=True,exist_ok=True)
    lines = ['# Rime user dictionary','#@/db_name\trime_ice','#@/db_type\tuserdb',
             '#@/tick\t1','#@/user_id\tremote']
    local = dest.parent/device/'rime_ice.userdb.txt'
    counts = {}
    if local.exists():
        for line in local.read_text('utf8').splitlines():
            if line.startswith('#') or not line:
                continue
            reading,word,props = line.split('\t')
            counts[word+'\t'+reading.strip()] = int(props.split()[0].removeprefix('c='))
    for key,(present,clock) in doc.items():
        word,reading = key.split('\t')
        if present:
            count = counts.get(key,0)
            if count < 0:
                # Revive only an acknowledged deletion. Rime compares absolute counts.
                if not clock or (previous or {}).get(key)!=[False,clock]:
                    continue
                count = abs(count)+1
            elif count > 0:
                continue
            else:
                count = 1
            lines.append(f'{reading} \t{word}\tc={count} d=1 t=1')
    (dest/'rime_ice.userdb.txt').write_text('\n'.join(lines)+'\n','utf8')


async def main():
    for device in ('user','desktop'):
        root = out/device
        root.mkdir(exist_ok=True)
        with (root/'installation.yaml').open('x',encoding='utf8') as config:
            config.write(f'installation_id: {device}\nsync_dir: "{(root/"sync").as_posix()}"\n')
    token,key = os.urandom(32).hex(),os.urandom(32)
    store = Store(out/'account.sqlite',os.urandom(32))
    async with TestClient(TestServer(create_app(store,lambda *_:None,token))) as client:
        def state(device):
            return RimeState(out/device/'local.sqlite',key)
        async def push(device,word=None,present=True):
            if word:
                state(device).record(word,exported(device,word,present),present)
            return await state(device).exchange(client,token)
        run('win-before')
        run('phone-learn')
        run('phone-sync')
        phone = await push('user','殷重')
        pc = await push('desktop')
        receive('desktop',pc)
        run('win-sync')
        run('win-learn')
        run('win-sync')
        state('desktop').confirm_applied(pc)
        pc = await push('desktop','尹重')
        phone = await push('user')
        receive('user',phone)
        run('phone-sync')
        run('phone-check')
        state('user').confirm_applied(phone)
        run('win-delete')
        run('win-sync')
        pc = await push('desktop','殷重',False)
        phone = await push('user')
        assert phone==pc and not phone['殷重\tyin zhong'][0]
        assert state('user').read()['applied']!=phone
        receive('user',phone)
        run('phone-remote-delete')
        run('phone-sync')
        exported('user','殷重',False)
        state('user').confirm_applied(phone)
        run('phone-relearn')
        run('phone-sync')
        phone = await push('user','殷重')
        deleted = state('desktop').read()['applied']
        pc = await push('desktop')
        assert pc==phone and phone['殷重\tyin zhong'][0]
        receive('desktop',pc,deleted)
        run('win-sync')
        run('win-check')
        state('desktop').confirm_applied(pc)
        run('win-sync')
        receive('desktop',pc,pc)
        run('win-sync')
        run('win-check')
        snapshot = (out/'desktop/sync/desktop/rime_ice.userdb.txt').read_text('utf8')
        assert 'yin zhong \t殷重\tc=2 ' in snapshot
        for device in ('desktop','user'):
            saved = state(device).read()
            assert saved['local']==saved['applied']==saved['acknowledged']
        print('Encrypted round trip, deletion and relearning passed.')


asyncio.run(main())
