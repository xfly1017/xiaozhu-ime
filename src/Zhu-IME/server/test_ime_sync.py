import tempfile
import unittest
from pathlib import Path

from aiohttp.test_utils import TestClient, TestServer

from ime_sync import Store, create_app, valid_learning


TEST_TOKEN = "test-token-with-at-least-thirty-two-bytes"
LEARNING = "focus-learning-v1\nS\t小注同学\t3\nP\t9466\t小注\t1\n"


class StoreTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.clock = [1_000_000.0]
        self.store = Store(Path(self.tmp.name) / "sync.sqlite", b"secret" * 8,
                           now=lambda: self.clock[0])
        self.sent = []

    def tearDown(self):
        self.tmp.cleanup()

    def test_phone_code_rate_limit_and_account_isolation(self):
        self.assertTrue(self.store.issue_code("+8613812345678", "1.2.3.4",
                                               lambda phone, code: self.sent.append((phone, code))))
        self.assertFalse(self.store.issue_code("+8613812345678", "1.2.3.4", self.sent.append))
        self.assertIsNone(self.store.verify_code("+8613812345678", "000000"))
        token = self.store.verify_code("+8613812345678", self.sent[0][1])
        self.assertIsNotNone(token)
        self.assertIsNone(self.store.verify_code("+8613812345678", self.sent[0][1]))
        account = self.store.account_for(token)
        self.assertIsNotNone(account)
        self.assertTrue(self.store.put_snapshot(account, "android_device_123", 1, LEARNING))
        self.assertFalse(self.store.put_snapshot(account, "android_device_123", 0, LEARNING))
        self.assertEqual(len(self.store.snapshots(account)), 1)

        self.clock[0] += 61
        other_codes = []
        self.assertTrue(self.store.issue_code("+8613912345678", "1.2.3.4",
                                               lambda phone, code: other_codes.append(code)))
        other = self.store.account_for(self.store.verify_code("+8613912345678", other_codes[0]))
        self.assertEqual(self.store.snapshots(other), [])

    def test_expiry_and_learning_validation(self):
        self.store.issue_code("+8613812345678", "1.2.3.4",
                              lambda phone, code: self.sent.append(code))
        self.clock[0] += 301
        self.assertIsNone(self.store.verify_code("+8613812345678", self.sent[0]))
        self.assertTrue(valid_learning(LEARNING))
        self.assertTrue(valid_learning("focus-learning-v1\nP\tnixianzai\t你现在\t1\n"))
        self.assertFalse(valid_learning("focus-learning-v1\nP\tni23\t你\t1\n"))
        bad = "focus-learning-v1\nS\tsecret\nlog\t1\n"
        self.assertFalse(valid_learning(bad))

    def test_wrong_codes_lock_challenge_without_creating_account(self):
        self.store.issue_code("+8613812345678", "1.2.3.4",
                              lambda phone, code: self.sent.append(code))
        wrong = "000000" if self.sent[0] != "000000" else "111111"
        for _ in range(5):
            self.assertIsNone(self.store.verify_code("+8613812345678", wrong))
        self.assertIsNone(self.store.verify_code("+8613812345678", self.sent[0]))

    def test_single_user_bootstrap_account(self):
        account = self.store.ensure_single_user_account()
        self.assertEqual(account, self.store.ensure_single_user_account())
        token = self.store.issue_session(account)
        self.assertEqual(self.store.account_for(token), account)
        self.clock[0] += 30 * 86400 + 1
        self.assertIsNone(self.store.account_for(token))

    def test_transfer_devices_are_separate_from_learning_and_other_accounts(self):
        first = self.store.ensure_single_user_account()
        self.store.ensure_test_account()
        self.assertTrue(self.store.put_transfer_device(first, "windows_device_123",
                                                       "windows-ime", "Desktop", "A" * 43))
        self.assertEqual(len(self.store.transfer_devices(first)), 1)
        self.assertEqual(self.store.transfer_devices("ime-test-account"), [])
        self.assertEqual(self.store.snapshots(first), [])
        self.assertFalse(self.store.delete_transfer_device("ime-test-account", "windows_device_123"))
        self.assertEqual(len(self.store.transfer_devices(first)), 1)


class ApiTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.clock = [1_000_000.0]
        store = Store(Path(self.tmp.name) / "sync.sqlite", b"secret" * 8,
                      now=lambda: self.clock[0])
        self.client = TestClient(TestServer(create_app(store, lambda *_: None, TEST_TOKEN)))
        await self.client.start_server()

    async def asyncTearDown(self):
        await self.client.close()
        self.tmp.cleanup()

    async def test_test_account_and_snapshot_contract(self):
        path = "/ime/sync/v1/devices/android_device_123/learning"
        response = await self.client.put(path, json={"revision": 1, "learning": LEARNING})
        self.assertEqual(response.status, 401)
        headers = {"Authorization": f"Bearer {TEST_TOKEN}"}
        response = await self.client.put(path, json={"revision": 1, "learning": LEARNING}, headers=headers)
        self.assertEqual(response.status, 200)
        response = await self.client.get("/ime/sync/v1/learning", headers=headers)
        self.assertEqual(response.status, 200)
        data = await response.json()
        self.assertEqual(data["snapshots"][0]["learning"], LEARNING)
        response = await self.client.put(path, json={"revision": 0, "learning": LEARNING}, headers=headers)
        self.assertEqual(response.status, 400)
        response = await self.client.put(path, json={"revision": 1, "learning": "focus-learning-v1\n"}, headers=headers)
        self.assertEqual(response.status, 409)
        response = await self.client.put(path, json={"revision": 2, "learning": "focus-learning-v1\n"}, headers=headers)
        self.assertEqual(response.status, 200)

    async def test_test_mode_disables_sms_registration(self):
        response = await self.client.post("/ime/sync/v1/auth/request-code",
                                          json={"phone": "+8613812345678"})
        self.assertEqual(response.status, 503)

    async def test_knowledge_ciphertext_is_account_scoped_and_revisioned(self):
        path = "/ime/sync/v1/knowledge"
        auth = {"Authorization": f"Bearer {TEST_TOKEN}"}
        blob = "focus-knowledge-v1." + "A" * 40
        response = await self.client.get(path)
        self.assertEqual(response.status, 401)
        response = await self.client.get(path, headers=auth)
        self.assertEqual(await response.json(), {"revision": 0, "blob": None})
        response = await self.client.put(path, headers=auth,
                                         json={"expectedRevision": 0, "blob": blob})
        self.assertEqual(response.status, 200)
        response = await self.client.put(path, headers=auth,
                                         json={"expectedRevision": 0, "blob": blob})
        self.assertEqual(response.status, 409)
        response = await self.client.get(path, headers=auth)
        self.assertEqual(await response.json(), {"revision": 1, "blob": blob})
        response = await self.client.put(path, headers=auth,
                                         json={"expectedRevision": 1, "blob": "plaintext"})
        self.assertEqual(response.status, 400)

    async def test_clipboard_requires_auth_and_valid_payload(self):
        path = "/ime/sync/v1/clipboard"
        auth = {"Authorization": f"Bearer {TEST_TOKEN}"}
        response = await self.client.get(path)
        self.assertEqual(response.status, 401)
        response = await self.client.put(path, headers=auth, json={"deviceId": "android_device_123", "messageId": "message_identifier_123", "blob": "A" * 38})
        self.assertEqual(response.status, 200)
        response = await self.client.get(path, headers=auth)
        self.assertEqual((await response.json())["message"]["messageId"], "message_identifier_123")
        self.clock[0] += 121
        response = await self.client.get(path, headers=auth)
        self.assertIsNone((await response.json())["message"])
        response = await self.client.put(path, headers=auth, json={"deviceId": "short", "messageId": "message_identifier_123", "blob": "plaintext"})
        self.assertEqual(response.status, 400)

    async def test_pairing_requires_login_and_separate_poll_secret(self):
        response = await self.client.post("/ime/sync/v1/pairings")
        self.assertEqual(response.status, 401)
        auth = {"Authorization": f"Bearer {TEST_TOKEN}"}
        response = await self.client.post("/ime/sync/v1/pairings", headers=auth)
        self.assertEqual(response.status, 200)
        pair = await response.json()
        path = f"/ime/sync/v1/pairings/{pair['pairId']}"
        response = await self.client.get(path, headers={"X-Ime-Pair-Secret": pair["claimSecret"]})
        self.assertEqual(response.status, 404)
        poll = {"X-Ime-Pair-Secret": pair["pollSecret"]}
        response = await self.client.get(path, headers=poll)
        self.assertEqual(response.status, 202)
        response = await self.client.post(path + "/claim", json={"claimSecret": pair["claimSecret"]})
        self.assertEqual(response.status, 200)
        token = (await response.json())["token"]
        response = await self.client.post(path + "/claim", json={"claimSecret": "wrong"}, headers=auth)
        self.assertEqual(response.status, 404)
        response = await self.client.post(path + "/claim", json={"claimSecret": pair["claimSecret"]}, headers=auth)
        self.assertEqual(response.status, 409)
        response = await self.client.get(path, headers=poll)
        self.assertEqual(response.status, 200)
        response = await self.client.get("/ime/sync/v1/learning",
                                         headers={"Authorization": f"Bearer {token}"})
        self.assertEqual(response.status, 200)
        response = await self.client.post("/ime/sync/v1/auth/refresh",
                                          headers={"Authorization": f"Bearer {token}"})
        self.assertEqual(response.status, 200)
        refreshed = (await response.json())["token"]
        self.assertNotEqual(refreshed, token)
        response = await self.client.get("/ime/sync/v1/learning",
                                         headers={"Authorization": f"Bearer {refreshed}"})
        self.assertEqual(response.status, 200)
        response = await self.client.get(path, headers=poll)
        self.assertEqual(response.status, 404)

    async def test_transfer_device_directory_is_account_scoped_and_key_is_fixed(self):
        path = "/ime/sync/v1/transfer/devices"
        device = path + "/android_device_123"
        auth = {"Authorization": f"Bearer {TEST_TOKEN}"}
        payload = {"kind": "android-ime", "name": "Phone", "publicKey": "A" * 43}
        response = await self.client.get(path)
        self.assertEqual(response.status, 401)
        response = await self.client.put(device, json=payload)
        self.assertEqual(response.status, 401)
        response = await self.client.put(device, headers=auth, json=payload)
        self.assertEqual(response.status, 200)
        response = await self.client.put(path + "/short", headers=auth, json=payload)
        self.assertEqual(response.status, 400)
        response = await self.client.put(path + "/android_device_456", headers=auth,
                                         json={**payload, "kind": "unknown"})
        self.assertEqual(response.status, 400)
        response = await self.client.put(path + "/android_device_456", headers=auth,
                                         json={**payload, "kind": []})
        self.assertEqual(response.status, 400)
        response = await self.client.get(path, headers=auth)
        self.assertEqual((await response.json())["devices"], [{"deviceId": "android_device_123", **payload}])
        response = await self.client.put(device, headers=auth,
                                         json={**payload, "publicKey": "B" * 43})
        self.assertEqual(response.status, 409)
        response = await self.client.delete(device, headers=auth)
        self.assertEqual(response.status, 204)
        response = await self.client.get(path, headers=auth)
        self.assertEqual((await response.json())["devices"], [])


if __name__ == "__main__":
    unittest.main()
