import tempfile,unittest
from pathlib import Path
from aiohttp.test_utils import TestClient,TestServer
from ime_sync import Store,create_app

class MatureLearningApiTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.store=Store(Path(self.tmp.name)/'sync.sqlite',b'synthetic-secret'*4)
        self.token='synthetic-test-token-32-characters-long'
        self.client=TestClient(TestServer(create_app(self.store,lambda *_:None,self.token)))
        await self.client.start_server()
        self.headers={'Authorization':'Bearer '+self.token}
    async def asyncTearDown(self):
        await self.client.close();self.tmp.cleanup()
    async def test_auth_cas_and_separation(self):
        path='/ime/sync/v1/mature-learning'
        self.assertEqual((await self.client.get(path)).status,401)
        reply=await self.client.get(path,headers=self.headers)
        self.assertEqual(await reply.json(),{'revision':0,'blob':None})
        body={'expectedRevision':0,'blob':'focus-mature-v1.'+'A'*40}
        self.assertEqual((await self.client.put(path,json=body,headers=self.headers)).status,200)
        self.assertEqual((await self.client.put(path,json=body,headers=self.headers)).status,409)
        self.assertEqual(self.store.snapshots('ime-test-account'),[])
        self.assertEqual(self.store.knowledge('ime-test-account')['revision'],0)
    async def test_plaintext_and_wrong_format_rejected(self):
        for value in ['focus-mature-learning-v1\n','focus-knowledge-v1.'+'A'*40]:
            reply=await self.client.put('/ime/sync/v1/mature-learning',json={'expectedRevision':0,'blob':value},headers=self.headers)
            self.assertEqual(reply.status,400)

if __name__=='__main__':unittest.main()
