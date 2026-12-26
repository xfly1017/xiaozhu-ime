"""Windows scheduled Rime exchange. Use Weasel's own sync, never an open DB."""
import asyncio
import ctypes as c
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
from urllib.error import HTTPError

from rime_state import RimeState


class Transport:
    def __init__(self, owner, bearer):
        self.owner, self.bearer = owner, bearer

    def get(self, path, **kwargs):
        return self.request('GET', path)

    def put(self, path, **kwargs):
        return self.request('PUT', path, kwargs['json'])

    def request(self, method, path, body=None):
        try:
            self.status,self.data = self.owner.request(method,path,self.bearer,body)
        except HTTPError as error:
            self.status,self.data = error.code,None
            error.close()
        return self

    async def json(self):
        return self.data

    async def __aenter__(self):
        return self

    async def __aexit__(self,*args):
        return False


def counts(path):
    result = {}
    for line in path.read_text('utf8').splitlines():
        if not line or line.startswith('#'):
            continue
        reading,word,props = line.split('\t')
        reading = reading.strip()
        if not re.fullmatch('[一-鿿㐀-䶿]{2,64}',word):
            continue
        if not re.fullmatch('[a-z]{1,8}( [a-z]{1,8})*',reading) or len(reading.split())!=len(word):
            continue
        count = int(props.split()[0].removeprefix('c='))
        if count:
            result[word+'\t'+reading] = count
    return result


def idle_ms():
    info = (c.c_uint32*2)(8,0)
    if not c.windll.user32.GetLastInputInfo(c.byref(info)):
        return 0
    return (c.windll.kernel32.GetTickCount()-info[1]) & 0xffffffff


def idle():
    """Kept for callers. Upload no longer waits for this; apply waits for a short pause."""
    return idle_ms()>=1500


def userdb_stamp():
    folder = Path(os.environ['APPDATA'])/'Rime'/'rime_ice.userdb'
    if not folder.is_dir():
        return 0
    return max((item.stat().st_mtime_ns for item in folder.iterdir()), default=0)


def native():
    subprocess.run(['C:/Program Files/XiaozhuIME/WeaselDeployer.exe','/sync'],
                   env=dict(os.environ, XIAOZHU_BACKGROUND_SYNC='1'),
                   timeout=60,check=True,creationflags=subprocess.CREATE_NO_WINDOW)


def _uses(value):
    if isinstance(value,list) and len(value)>=3 and type(value[2]) is int:
        return max(0,min(32,value[2]))
    return 1 if value and value[0] else 0


def _same(left, right):
    return bool(left and right and left[0]==right[0] and left[1]==right[1])


def incoming(doc, applied, local):
    changes = {}
    for entry,value in doc.items():
        if _same(applied.get(entry), value) and (not value[0] or local.get(entry,0)>=_uses(value)):
            continue
        n = local.get(entry,0)
        active,clock = value[0],value[1]
        want = max(_uses(value),1) if active else 0
        if active and n<want:
            if n<0 and not _same(applied.get(entry),[False,clock,0]):
                continue
            changes[entry] = max(want, abs(n)+1)
        elif not active and n>0:
            changes[entry] = -(n+1)
    return changes


def apply(root, changes):
    lines = ['# Rime user dictionary','#@/db_name\trime_ice','#@/db_type\tuserdb',
             '#@/tick\t1','#@/user_id\tpaired']
    for key,count in changes.items():
        word,reading = key.split('\t')
        lines.append(f'{reading} \t{word}\tc={count} d=1 t=1')
    with tempfile.TemporaryDirectory(dir=root,prefix='paired-') as tmp:
        (Path(tmp)/'rime_ice.userdb.txt').write_text('\n'.join(lines)+'\n','utf8')
        native()
    native()


INTERVAL = 30 * 60


def due(owner, force=False):
    if force or (owner.ROOT / 'rime-sync-disabled').exists():
        return force
    ok = owner.ROOT / 'rime-sync-ok'
    if ok.exists() and time.time() - ok.stat().st_mtime < INTERVAL:
        return False
    fail = owner.ROOT / 'rime-sync-fail'
    if not fail.exists():
        return True
    try:
        misses = max(1, int(fail.read_text('ascii').strip()))
    except ValueError:
        misses = 1
    wait = min(INTERVAL, 5 * 60 * (2 ** min(misses - 1, 3)))
    return time.time() - fail.stat().st_mtime >= wait


def note_success(owner):
    (owner.ROOT / 'rime-sync-ok').touch()
    (owner.ROOT / 'rime-sync-fail').unlink(missing_ok=True)


def note_failure(owner):
    path = owner.ROOT / 'rime-sync-fail'
    misses = 1
    if path.exists():
        try:
            misses = min(6, int(path.read_text('ascii').strip()) + 1)
        except ValueError:
            misses = 1
    path.write_text(str(misses), 'ascii')


def sync(owner,bearer,*,baseline=False,force=False):
    if not baseline and not due(owner, force):
        return
    if baseline:
        return _exchange(owner,bearer,baseline=True)
    marker = owner.ROOT / 'rime-sync-warning'
    try:
        completed = _exchange(owner,bearer)
    except Exception:
        note_failure(owner)
        if not marker.exists():
            try:
                subprocess.Popen(['powershell.exe','-NoProfile','-NonInteractive','-Command',
                    'Add-Type -AssemblyName System.Windows.Forms; '
                    '$icon = New-Object System.Windows.Forms.NotifyIcon; '
                    '$icon.Icon = [System.Drawing.SystemIcons]::Warning; $icon.Visible = $true; '
                    '$icon.ShowBalloonTip(8000,"小住输入法","词库同步失败，下次将自动重试。","Warning"); '
                    'Start-Sleep -Seconds 10; $icon.Dispose()'],
                    creationflags=subprocess.CREATE_NO_WINDOW)
                marker.touch()
            except OSError:
                pass
        raise
    if completed:
        note_success(owner)
        marker.unlink(missing_ok=True)


def _acquire():
    kernel = c.WinDLL('kernel32', use_last_error=True)
    handle = kernel.CreateMutexW(None, False, 'Local\\XiaozhuRimeExchange')
    if not handle:
        return None
    waited = kernel.WaitForSingleObject(handle, 0)
    if waited not in (0, 128):
        kernel.CloseHandle(handle)
        return None
    return handle


def _exchange(owner,bearer,*,baseline=False):
    if not owner.KNOWLEDGE_KEY.exists() or (owner.ROOT/'rime-sync-disabled').exists():
        return
    held = _acquire()
    if held is None:
        return
    started = time.perf_counter()
    try:
        return _exchange_locked(owner,bearer,baseline=baseline,started=started)
    finally:
        c.windll.kernel32.ReleaseMutex(held)
        c.windll.kernel32.CloseHandle(held)


def _exchange_locked(owner,bearer,*,baseline,started):
    root = Path(os.environ['APPDATA'])/'Rime/sync'
    snapshots = list(root.glob('*/rime_ice.userdb.txt'))
    if len(snapshots)!=1:
        raise RuntimeError('Expected one local Rime snapshot')
    path = snapshots[0]
    state = RimeState(owner.ROOT/'rime-paired-v1.sqlite',owner.knowledge_key())
    if baseline:
        if 'counts' in state.read():
            raise RuntimeError('Already initialized')
        state.observe(counts(path))
        return
    stamp_path = owner.ROOT/'rime-userdb-stamp'
    recorded = stamp_path.read_text('ascii') if stamp_path.exists() else ''
    exported = False
    export_ms = 0
    if recorded.strip()!=str(userdb_stamp()):
        previous = path.stat().st_mtime_ns
        export_started = time.perf_counter()
        native()
        export_ms = int((time.perf_counter()-export_started)*1000)
        if path.stat().st_mtime_ns==previous:
            raise RuntimeError('Rime export did not refresh')
        stamp_path.write_text(str(userdb_stamp()),'ascii')
        exported = True
    local = counts(path)
    state.observe(local)
    exchange_started = time.perf_counter()
    doc = asyncio.run(state.exchange(Transport(owner,bearer),bearer))
    network_ms = int((time.perf_counter()-exchange_started)*1000)
    changes = incoming(doc,state.read()['applied'],local)
    pending = owner.ROOT/'rime-apply-pending'
    applied_ms = 0
    if changes and idle_ms()<1500:
        pending.write_text(str(int(time.time())),'ascii')
    elif changes:
        apply_started = time.perf_counter()
        apply(root,changes)
        applied_ms = int((time.perf_counter()-apply_started)*1000)
        local = counts(path)
        state.observe(local, echo=changes)
        pending.unlink(missing_ok=True)
        stamp_path.write_text(str(userdb_stamp()),'ascii')
    else:
        pending.unlink(missing_ok=True)
    confirmed = {k:v for k,v in doc.items() if (local.get(k,0)>0)==v[0]}
    state.confirm_applied(confirmed)
    if len(confirmed)!=len(doc) and not pending.exists():
        raise RuntimeError('Rime application pending')
    total_ms = int((time.perf_counter()-started)*1000)
    trace = (f'exported={int(exported)} export_ms={export_ms} network_ms={network_ms} '
             f'apply_ms={applied_ms} total_ms={total_ms} changes={len(changes)} '
             f'deferred={int(pending.exists())} words={len(doc)}\n')
    (owner.ROOT/'rime-sync-trace.txt').write_text(trace,'ascii')
    return True
