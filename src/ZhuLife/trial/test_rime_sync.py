import asyncio
import os
from pathlib import Path
import sys
import tempfile
import unittest
from aiohttp.test_utils import TestClient, TestServer
from cryptography.exceptions import InvalidTag
from rime_sync import PATH, change, merge, sync
from rime_state import RimeState
from windows_rime_sync import incoming
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'Zhu-IME/server'))
from ime_sync import Store, create_app


class SyncTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name)/'local.sqlite'
        self.token = os.urandom(32).hex()
        self.key = os.urandom(32)
        self.store = Store(Path(tmp.name)/'db',os.urandom(32))
        app = create_app(self.store,lambda *_: None,self.token)
        self.client = TestClient(TestServer(app))
        await self.client.start_server()
        self.addAsyncCleanup(self.client.close)

    async def push(self,doc):
        return await sync(self.client,self.token,self.key,doc)

    async def test_offline_restart_and_pairing_isolation(self):
        state = RimeState(self.path,self.key)
        state.record('殷重','yin zhong',True)
        state.record('殷重','yin zhong',False)
        before = state.read()
        with patch('rime_state.sync',side_effect=ConnectionError):
            with self.assertRaises(ConnectionError):
                await state.exchange(self.client,self.token)
        other = RimeState(self.path,os.urandom(32))
        self.assertEqual(other.read()['local'],{})
        state = RimeState(self.path,self.key)
        self.assertEqual(state.read(),before)
        self.assertNotIn('殷重'.encode(),self.path.read_bytes())
        await state.exchange(self.client,self.token)
        self.assertEqual(await self.push({}),before['local'])
        self.assertEqual(state.read()['acknowledged'],before['local'])
        self.assertEqual(other.read()['local'],{})

    async def test_edit_during_upload(self):
        state = RimeState(self.path,self.key)
        state.record('银行','yin hang',True)
        old = state.read()['local']
        async def upload(*args):
            RimeState(self.path,self.key).record('银行','yin hang',False)
            return await sync(*args)
        with patch('rime_state.sync',upload):
            await state.exchange(self.client,self.token)
        state.confirm_applied(old)
        pending = state.read()
        self.assertNotEqual(pending['acknowledged'],pending['local'])
        self.assertEqual(pending['applied'],pending['local'])
        await state.exchange(self.client,self.token)
        self.assertEqual(await self.push({}),pending['local'])

    def test_windows_baseline_and_remote_relearn(self):
        state = RimeState(self.path,self.key)
        original = '银行\tyin hang'
        learned = '殷重\tyin zhong'
        state.observe({original:1})
        state.observe({original:2,learned:1})
        self.assertEqual(set(state.read()['local']),{learned})
        state.observe({original:2,learned:-1})
        deleted = state.read()['local']
        self.assertFalse(deleted[learned][0])
        restored = change(deleted,'phone','殷重','yin zhong',True)
        self.assertEqual(incoming(restored,deleted,{learned:-1}),{learned:2})
        self.assertEqual(incoming(restored,restored,{learned:2}),{})
        self.assertEqual(incoming(deleted,restored,{learned:2}),{learned:-3})
        boosted = {'静茶\tjing cha':[True,{},8]}
        self.assertEqual(incoming(boosted,{},{'静茶\tjing cha':1}),{'静茶\tjing cha':8})
        self.assertEqual(incoming(boosted,{},{'静茶\tjing cha':9}),{})
        low = change({},'pc','静茶','jing cha',True,1)
        high = change({},'phone','静茶','jing cha',True,6)
        self.assertEqual(merge(low,high)['静茶\tjing cha'][2],6)
        self.assertEqual(merge(high,low)['静茶\tjing cha'][2],6)

    async def test_conflict_and_replay(self):
        left = change({},'phone','殷重','yin zhong',True)
        right = change({},'pc','尹重','yin zhong',True)
        await asyncio.gather(self.push(left),self.push(right))
        both = await self.push({})
        self.assertEqual(both,merge(left,right))
        removed = await self.push(change(both,'pc','殷重','yin zhong',False))
        self.assertEqual(await self.push(left),removed)
        restored = await self.push(change(removed,'phone','殷重','yin zhong',True))
        self.assertTrue(restored['殷重\tyin zhong'][0])
        self.assertEqual(await self.push(removed),restored)
        self.assertEqual(self.store.rime_learning('ime-test-account')['revision'],4)
        self.assertEqual(self.store.mature_learning('ime-test-account')['revision'],0)

    async def test_auth_and_encryption(self):
        self.assertEqual((await self.client.get(PATH)).status,401)
        headers = {'Authorization':'Bearer '+self.token}
        for blob in ('殷重','focus-mature-v1.'+'a'*48):
            reply = await self.client.put(PATH,headers=headers,json={'expectedRevision':0,'blob':blob})
            self.assertEqual(reply.status,400)
        await self.push(change({},'pc','殷重','yin zhong',True))
        with self.assertRaises(InvalidTag):
            await sync(self.client,self.token,os.urandom(32),{})
        self.assertEqual(self.store.rime_learning('ime-test-account')['revision'],1)

    def test_concurrent_deletions(self):
        a = change({},'pc','银行','yin hang',False)
        b = change({},'phone','银行','yin hang',False)
        stale = change(a,'pc','银行','yin hang',True)
        self.assertEqual(merge(stale,b),merge(a,b))
        self.assertEqual(merge(stale,b),merge(b,stale))
        self.assertEqual(merge(stale,merge(a,b)),merge(merge(stale,a),b))
