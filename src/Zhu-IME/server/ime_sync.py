"""Isolated IME account and learning snapshot service, mounted behind HTTPS."""

import hashlib
import hmac
import os
import re
import secrets
import sqlite3
import sys
import time
from contextlib import contextmanager
from pathlib import Path

from aiohttp import web


PHONE_RE = re.compile(r"^\+86[1-9][0-9]{10}$")
DEVICE_RE = re.compile(r"^[a-zA-Z0-9_-]{16,80}$")
T9_RE = re.compile(r"^(?:[2-9]{4,64}|[a-z]{4,64})$")
MAX_BODY = 64 * 1024
MAX_KNOWLEDGE_BODY = 3 * 1024 * 1024
KNOWLEDGE_RE = re.compile(r"^focus-knowledge-v1\.[A-Za-z0-9_-]{38,4000000}$")
MATURE_RE = re.compile(r"^focus-mature-v1\.[A-Za-z0-9_-]{38,3000000}$")
RIME_RE = re.compile(r"^focus-rime-v1\.[A-Za-z0-9_-]{38,3000000}$")
TRANSFER_KEY_RE = re.compile(r"^[A-Za-z0-9_-]{43}$")
TRANSFER_KINDS = {"windows-ime", "android-ime", "xiaozhu"}


def digest(secret: bytes, value: str) -> str:
    return hmac.new(secret, value.encode("utf-8"), hashlib.sha256).hexdigest()


def valid_word(value: object) -> bool:
    return isinstance(value, str) and 1 <= len(value) <= 32 and all(ord(ch) >= 32 and ord(ch) != 127 for ch in value)


def valid_learning(data: object) -> bool:
    if not isinstance(data, str) or len(data.encode("utf-8")) > MAX_BODY:
        return False
    lines = data.splitlines()
    if not lines or lines[0] != "focus-learning-v1" or len(lines) > 2001:
        return False
    seen = set()
    for line in lines[1:]:
        fields = line.split("\t")
        if not fields or fields[0] not in ("S", "P"):
            return False
        if fields[0] == "S":
            if len(fields) != 3 or not valid_word(fields[1]) or not fields[2].isdecimal() or not 1 <= int(fields[2]) <= 20:
                return False
            key = ("S", fields[1])
        else:
            if len(fields) != 4 or not T9_RE.fullmatch(fields[1]) or not valid_word(fields[2]) or not fields[3].isdecimal() or not 1 <= int(fields[3]) <= 2:
                return False
            key = ("P", fields[1])
        if key in seen:
            return False
        seen.add(key)
    return True


class Store:
    def __init__(self, path: Path, secret: bytes, now=time.time):
        self.path = path
        self.secret = secret
        self.now = now
        path.parent.mkdir(parents=True, exist_ok=True)
        with self.connect() as db:
            db.executescript("""
                CREATE TABLE IF NOT EXISTS accounts (
                    id TEXT PRIMARY KEY, phone_hash TEXT UNIQUE NOT NULL, created REAL NOT NULL);
                CREATE TABLE IF NOT EXISTS challenges (
                    phone_hash TEXT PRIMARY KEY, code_hash TEXT NOT NULL,
                    expires REAL NOT NULL, attempts INTEGER NOT NULL);
                CREATE TABLE IF NOT EXISTS sends (
                    scope TEXT NOT NULL, subject_hash TEXT NOT NULL, day INTEGER NOT NULL,
                    count INTEGER NOT NULL, last_sent REAL NOT NULL,
                    PRIMARY KEY(scope, subject_hash, day));
                CREATE TABLE IF NOT EXISTS sessions (
                    token_hash TEXT PRIMARY KEY, account_id TEXT NOT NULL,
                    expires REAL NOT NULL, FOREIGN KEY(account_id) REFERENCES accounts(id));
                CREATE TABLE IF NOT EXISTS snapshots (
                    account_id TEXT NOT NULL, device_id TEXT NOT NULL, revision INTEGER NOT NULL,
                    payload TEXT NOT NULL, updated REAL NOT NULL,
                    PRIMARY KEY(account_id, device_id));
                CREATE TABLE IF NOT EXISTS knowledge (
                    account_id TEXT PRIMARY KEY, revision INTEGER NOT NULL,
                    payload TEXT NOT NULL, updated REAL NOT NULL,
                    FOREIGN KEY(account_id) REFERENCES accounts(id));
                CREATE TABLE IF NOT EXISTS mature_learning (
                    account_id TEXT PRIMARY KEY, revision INTEGER NOT NULL,
                    payload TEXT NOT NULL, updated REAL NOT NULL,
                    FOREIGN KEY(account_id) REFERENCES accounts(id));
                CREATE TABLE IF NOT EXISTS rime_learning (
                    account_id TEXT PRIMARY KEY, revision INTEGER NOT NULL,
                    payload TEXT NOT NULL, updated REAL NOT NULL,
                    FOREIGN KEY(account_id) REFERENCES accounts(id));
                CREATE TABLE IF NOT EXISTS transfer_devices (
                    account_id TEXT NOT NULL, device_id TEXT NOT NULL,
                    kind TEXT NOT NULL, name TEXT NOT NULL, public_key TEXT NOT NULL,
                    updated REAL NOT NULL, PRIMARY KEY(account_id, device_id),
                    FOREIGN KEY(account_id) REFERENCES accounts(id));
            """)

    @contextmanager
    def connect(self):
        db = sqlite3.connect(self.path, timeout=5)
        db.execute("PRAGMA foreign_keys=ON")
        try:
            with db:
                yield db
        finally:
            db.close()

    def issue_code(self, phone: str, ip: str, sender) -> bool:
        now = self.now()
        day = int(now // 86400)
        phone_hash = digest(self.secret, "phone:" + phone)
        ip_hash = digest(self.secret, "ip:" + ip)
        code = f"{secrets.randbelow(1_000_000):06d}"
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            for scope, subject_hash, limit in (("phone", phone_hash, 5), ("ip", ip_hash, 20)):
                row = db.execute(
                    "SELECT count,last_sent FROM sends WHERE scope=? AND subject_hash=? AND day=?",
                    (scope, subject_hash, day),
                ).fetchone()
                if row and (row[0] >= limit or (scope == "phone" and now - row[1] < 60)):
                    return False
            sender(phone, code)
            for scope, subject_hash in (("phone", phone_hash), ("ip", ip_hash)):
                db.execute("""INSERT INTO sends VALUES(?,?,?,?,?)
                    ON CONFLICT(scope,subject_hash,day) DO UPDATE SET
                    count=count+1,last_sent=excluded.last_sent""",
                    (scope, subject_hash, day, 1, now))
            db.execute("""INSERT INTO challenges VALUES(?,?,?,0)
                ON CONFLICT(phone_hash) DO UPDATE SET code_hash=excluded.code_hash,
                expires=excluded.expires,attempts=0""",
                (phone_hash, digest(self.secret, phone_hash + ":" + code), now + 300))
        return True

    def verify_code(self, phone: str, code: str) -> str | None:
        phone_hash = digest(self.secret, "phone:" + phone)
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT code_hash,expires,attempts FROM challenges WHERE phone_hash=?",
                             (phone_hash,)).fetchone()
            if not row or row[1] < self.now() or row[2] >= 5:
                return None
            db.execute("UPDATE challenges SET attempts=attempts+1 WHERE phone_hash=?", (phone_hash,))
            if not hmac.compare_digest(row[0], digest(self.secret, phone_hash + ":" + code)):
                return None
            db.execute("DELETE FROM challenges WHERE phone_hash=?", (phone_hash,))
            account = db.execute("SELECT id FROM accounts WHERE phone_hash=?", (phone_hash,)).fetchone()
            account_id = account[0] if account else secrets.token_urlsafe(18)
            if not account:
                db.execute("INSERT INTO accounts VALUES(?,?,?)", (account_id, phone_hash, self.now()))
            token = secrets.token_urlsafe(32)
            db.execute("INSERT INTO sessions VALUES(?,?,?)",
                       (digest(self.secret, "token:" + token), account_id, self.now() + 30 * 86400))
        return token

    def account_for(self, token: str) -> str | None:
        if len(token) > 128:
            return None
        with self.connect() as db:
            row = db.execute("SELECT account_id FROM sessions WHERE token_hash=? AND expires>?",
                             (digest(self.secret, "token:" + token), self.now())).fetchone()
            return row[0] if row else None

    def issue_session(self, account_id: str) -> str:
        token = secrets.token_urlsafe(32)
        with self.connect() as db:
            db.execute("INSERT INTO sessions VALUES(?,?,?)",
                       (digest(self.secret, "token:" + token), account_id,
                        self.now() + 30 * 86400))
        return token

    def ensure_test_account(self) -> None:
        with self.connect() as db:
            db.execute("INSERT OR IGNORE INTO accounts VALUES(?,?,?)",
                       ("ime-test-account", digest(self.secret, "phone:ime-test-account"),
                        self.now()))

    def ensure_single_user_account(self) -> str:
        account_id = "ime-owner-account"
        with self.connect() as db:
            db.execute("INSERT OR IGNORE INTO accounts VALUES(?,?,?)",
                       (account_id, digest(self.secret, "single-user-account"),
                        self.now()))
        return account_id

    def put_snapshot(self, account_id: str, device_id: str, revision: int, payload: str) -> bool:
        packed = payload
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT revision,payload FROM snapshots WHERE account_id=? AND device_id=?",
                             (account_id, device_id)).fetchone()
            if row and (revision < row[0] or (revision == row[0] and packed != row[1])):
                return False
            db.execute("""INSERT INTO snapshots VALUES(?,?,?,?,?)
                ON CONFLICT(account_id,device_id) DO UPDATE SET
                revision=excluded.revision,payload=excluded.payload,updated=excluded.updated""",
                (account_id, device_id, revision, packed, self.now()))
        return True

    def snapshots(self, account_id: str) -> list[dict]:
        with self.connect() as db:
            rows = db.execute("SELECT device_id,revision,payload FROM snapshots WHERE account_id=?",
                              (account_id,)).fetchall()
        return [{"deviceId": device, "revision": revision, "learning": payload}
                for device, revision, payload in rows]

    def knowledge(self, account_id: str) -> dict:
        with self.connect() as db:
            row = db.execute("SELECT revision,payload FROM knowledge WHERE account_id=?",
                             (account_id,)).fetchone()
        return {"revision": row[0], "blob": row[1]} if row else {"revision": 0, "blob": None}

    def put_knowledge(self, account_id: str, expected: int, blob: str) -> bool:
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT revision FROM knowledge WHERE account_id=?",
                             (account_id,)).fetchone()
            current = row[0] if row else 0
            if current != expected:
                return False
            db.execute("""INSERT INTO knowledge VALUES(?,?,?,?)
                ON CONFLICT(account_id) DO UPDATE SET
                revision=excluded.revision,payload=excluded.payload,updated=excluded.updated""",
                (account_id, current + 1, blob, self.now()))
        return True

    def put_transfer_device(self, account_id: str, device_id: str,
                            kind: str, name: str, public_key: str) -> bool:
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT public_key FROM transfer_devices WHERE account_id=? AND device_id=?",
                             (account_id, device_id)).fetchone()
            if row and row[0] != public_key:
                return False
            db.execute("""INSERT INTO transfer_devices VALUES(?,?,?,?,?,?)
                ON CONFLICT(account_id,device_id) DO UPDATE SET
                kind=excluded.kind,name=excluded.name,updated=excluded.updated""",
                (account_id, device_id, kind, name, public_key, self.now()))
        return True

    def mature_learning(self, account_id: str) -> dict:
        with self.connect() as db:
            row = db.execute("SELECT revision,payload FROM mature_learning WHERE account_id=?", (account_id,)).fetchone()
        return {"revision": row[0], "blob": row[1]} if row else {"revision": 0, "blob": None}

    def put_mature_learning(self, account_id: str, expected: int, blob: str) -> bool:
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT revision FROM mature_learning WHERE account_id=?", (account_id,)).fetchone()
            current = row[0] if row else 0
            if expected != current:
                return False
            db.execute("""INSERT INTO mature_learning VALUES(?,?,?,?)
                ON CONFLICT(account_id) DO UPDATE SET revision=excluded.revision,
                payload=excluded.payload,updated=excluded.updated""", (account_id, current+1, blob, self.now()))
        return True

    def rime_learning(self, account_id: str) -> dict:
        with self.connect() as db:
            row = db.execute("SELECT revision,payload FROM rime_learning WHERE account_id=?", (account_id,)).fetchone()
        return {"revision": row[0], "blob": row[1]} if row else {"revision": 0, "blob": None}

    def put_rime_learning(self, account_id: str, expected: int, blob: str) -> bool:
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT revision FROM rime_learning WHERE account_id=?", (account_id,)).fetchone()
            current = row[0] if row else 0
            if expected != current:
                return False
            db.execute("""INSERT INTO rime_learning VALUES(?,?,?,?)
                ON CONFLICT(account_id) DO UPDATE SET revision=excluded.revision,
                payload=excluded.payload,updated=excluded.updated""", (account_id, current+1, blob, self.now()))
        return True

    def transfer_devices(self, account_id: str) -> list[dict]:
        with self.connect() as db:
            rows = db.execute("""SELECT device_id,kind,name,public_key FROM transfer_devices
                WHERE account_id=? ORDER BY kind,name,device_id""", (account_id,)).fetchall()
        return [{"deviceId": device_id, "kind": kind, "name": name, "publicKey": key}
                for device_id, kind, name, key in rows]

    def delete_transfer_device(self, account_id: str, device_id: str) -> bool:
        with self.connect() as db:
            changed = db.execute("DELETE FROM transfer_devices WHERE account_id=? AND device_id=?",
                                 (account_id, device_id)).rowcount
        return changed == 1


async def body(request, limit=MAX_BODY):
    if request.content_length is not None and request.content_length > limit:
        raise web.HTTPRequestEntityTooLarge(max_size=limit, actual_size=request.content_length)
    try:
        return await request.json()
    except (ValueError, UnicodeDecodeError):
        raise web.HTTPBadRequest()


def create_app(store: Store, sender, test_token: str | None = None,
               sms_enabled: bool = True):
    app = web.Application(client_max_size=MAX_KNOWLEDGE_BODY)
    if test_token is not None and len(test_token) < 32:
        raise ValueError("test token must be at least 32 characters")
    if test_token is not None:
        store.ensure_test_account()
    pairings = {}
    clipboard_messages = {}

    async def clipboard(request):
        account_id = await account(request)
        now = store.now()
        for key, value in list(clipboard_messages.items()):
            if value["expires"] <= now:
                del clipboard_messages[key]
        item = clipboard_messages.get(account_id)
        if request.method == "GET":
            return web.json_response({"message": item}, headers={"Cache-Control": "no-store"})
        data = await body(request)
        device = data.get("deviceId") if isinstance(data, dict) else None
        message_id = data.get("messageId") if isinstance(data, dict) else None
        blob = data.get("blob") if isinstance(data, dict) else None
        if not isinstance(device, str) or not DEVICE_RE.fullmatch(device) or \
                not isinstance(message_id, str) or not DEVICE_RE.fullmatch(message_id) or \
                not isinstance(blob, str) or not re.fullmatch(r"[A-Za-z0-9_-]{38,60000}", blob):
            raise web.HTTPBadRequest()
        clipboard_messages[account_id] = {"deviceId": device, "messageId": message_id,
                                          "blob": blob, "expires": now + 120}
        return web.json_response({"stored": True}, headers={"Cache-Control": "no-store"})

    def pending_pairing(pair_id):
        for key, item in list(pairings.items()):
            if item["expires"] <= store.now():
                del pairings[key]
        return pairings.get(pair_id)

    async def request_code(request):
        if not sms_enabled or test_token is not None:
            raise web.HTTPServiceUnavailable(text="SMS registration is disabled in test mode")
        data = await body(request)
        phone = data.get("phone") if isinstance(data, dict) else None
        if not isinstance(phone, str) or not PHONE_RE.fullmatch(phone):
            raise web.HTTPBadRequest()
        # The private loopback service is reached only through Caddy, which
        # sets this header from the actual peer address in its dedicated route.
        ip = request.headers.get("X-Ime-Client-IP") or request.remote or "unknown"
        if not store.issue_code(phone, ip, sender):
            raise web.HTTPTooManyRequests()
        return web.json_response({"sent": True})

    async def verify_code(request):
        if not sms_enabled:
            raise web.HTTPServiceUnavailable(text="SMS registration is disabled")
        data = await body(request)
        phone = data.get("phone") if isinstance(data, dict) else None
        code = data.get("code") if isinstance(data, dict) else None
        if not isinstance(phone, str) or not PHONE_RE.fullmatch(phone) or not isinstance(code, str) or not re.fullmatch(r"[0-9]{6}", code):
            raise web.HTTPBadRequest()
        token = store.verify_code(phone, code)
        if token is None:
            raise web.HTTPUnauthorized()
        return web.json_response({"token": token, "expiresIn": 30 * 86400}, headers={"Cache-Control": "no-store"})

    async def account(request):
        auth = request.headers.get("Authorization", "")
        token = auth[7:] if auth.startswith("Bearer ") else ""
        if test_token is not None and hmac.compare_digest(token, test_token):
            return "ime-test-account"
        account_id = store.account_for(token) if token else None
        if account_id is None:
            raise web.HTTPUnauthorized()
        return account_id

    async def get_learning(request):
        account_id = await account(request)
        return web.json_response({"snapshots": store.snapshots(account_id)}, headers={"Cache-Control": "no-store"})

    async def refresh_session(request):
        account_id = await account(request)
        return web.json_response({"token": store.issue_session(account_id),
                                  "expiresIn": 30 * 86400},
                                 headers={"Cache-Control": "no-store"})

    async def put_learning(request):
        account_id = await account(request)
        device_id = request.match_info["device_id"]
        if not DEVICE_RE.fullmatch(device_id):
            raise web.HTTPBadRequest()
        data = await body(request)
        revision = data.get("revision") if isinstance(data, dict) else None
        learning = data.get("learning") if isinstance(data, dict) else None
        if type(revision) is not int or not 1 <= revision <= 2**53 or not valid_learning(learning):
            raise web.HTTPBadRequest()
        if not store.put_snapshot(account_id, device_id, revision, learning):
            raise web.HTTPConflict()
        return web.json_response({"stored": True})

    async def get_knowledge(request):
        account_id = await account(request)
        return web.json_response(store.knowledge(account_id),
                                 headers={"Cache-Control": "no-store"})

    async def mature_learning(request):
        account_id = await account(request)
        if request.method == "GET":
            return web.json_response(store.mature_learning(account_id), headers={"Cache-Control": "no-store"})
        data = await body(request, MAX_KNOWLEDGE_BODY)
        expected = data.get("expectedRevision") if isinstance(data, dict) else None
        blob = data.get("blob") if isinstance(data, dict) else None
        if type(expected) is not int or not 0 <= expected < 2**53 or not isinstance(blob, str) or not MATURE_RE.fullmatch(blob):
            raise web.HTTPBadRequest()
        if not store.put_mature_learning(account_id, expected, blob):
            raise web.HTTPConflict()
        return web.json_response({"revision": expected+1}, headers={"Cache-Control": "no-store"})

    async def rime_learning(request):
        account_id = await account(request)
        if request.method == "GET":
            return web.json_response(store.rime_learning(account_id), headers={"Cache-Control": "no-store"})
        data = await body(request, MAX_KNOWLEDGE_BODY)
        expected = data.get("expectedRevision") if isinstance(data, dict) else None
        blob = data.get("blob") if isinstance(data, dict) else None
        if type(expected) is not int or not 0 <= expected < 2**53 or not isinstance(blob, str) or not RIME_RE.fullmatch(blob):
            raise web.HTTPBadRequest()
        if not store.put_rime_learning(account_id, expected, blob):
            raise web.HTTPConflict()
        return web.json_response({"revision": expected+1}, headers={"Cache-Control": "no-store"})

    async def put_knowledge(request):
        account_id = await account(request)
        data = await body(request, MAX_KNOWLEDGE_BODY)
        expected = data.get("expectedRevision") if isinstance(data, dict) else None
        blob = data.get("blob") if isinstance(data, dict) else None
        if type(expected) is not int or not 0 <= expected < 2**53 or not isinstance(blob, str) or \
                len(blob) > MAX_KNOWLEDGE_BODY or not KNOWLEDGE_RE.fullmatch(blob):
            raise web.HTTPBadRequest()
        if not store.put_knowledge(account_id, expected, blob):
            raise web.HTTPConflict()
        return web.json_response({"revision": expected + 1})

    async def get_transfer_devices(request):
        account_id = await account(request)
        return web.json_response({"devices": store.transfer_devices(account_id)},
                                 headers={"Cache-Control": "no-store"})

    async def put_transfer_device(request):
        account_id = await account(request)
        device_id = request.match_info["device_id"]
        data = await body(request)
        kind = data.get("kind") if isinstance(data, dict) else None
        name = data.get("name") if isinstance(data, dict) else None
        key = data.get("publicKey") if isinstance(data, dict) else None
        if not DEVICE_RE.fullmatch(device_id) or not isinstance(kind, str) or kind not in TRANSFER_KINDS or \
                not isinstance(name, str) or not 1 <= len(name) <= 64 or \
                any(ord(ch) < 32 or ord(ch) == 127 or 0xD800 <= ord(ch) <= 0xDFFF for ch in name) or \
                not isinstance(key, str) or not TRANSFER_KEY_RE.fullmatch(key):
            raise web.HTTPBadRequest()
        if not store.put_transfer_device(account_id, device_id, kind, name, key):
            raise web.HTTPConflict(text="device key cannot be changed")
        return web.json_response({"registered": True})

    async def delete_transfer_device(request):
        account_id = await account(request)
        device_id = request.match_info["device_id"]
        if not DEVICE_RE.fullmatch(device_id):
            raise web.HTTPBadRequest()
        if not store.delete_transfer_device(account_id, device_id):
            raise web.HTTPNotFound()
        return web.Response(status=204)

    async def create_pairing(request):
        account_id = await account(request)
        pair_id = secrets.token_urlsafe(18)
        claim_secret = secrets.token_urlsafe(32)
        poll_secret = secrets.token_urlsafe(32)
        pairings[pair_id] = {
            "claim_hash": digest(store.secret, "claim:" + claim_secret),
            "poll_hash": digest(store.secret, "poll:" + poll_secret),
            "expires": store.now() + 300,
            "account_id": account_id,
            "claimed": False,
        }
        return web.json_response({"pairId": pair_id, "claimSecret": claim_secret,
                                  "pollSecret": poll_secret, "expiresIn": 300},
                                 headers={"Cache-Control": "no-store"})

    async def claim_pairing(request):
        item = pending_pairing(request.match_info["pair_id"])
        data = await body(request)
        secret = data.get("claimSecret") if isinstance(data, dict) else None
        if not item or not isinstance(secret, str) or len(secret) > 128 or not hmac.compare_digest(
                item["claim_hash"], digest(store.secret, "claim:" + secret)):
            raise web.HTTPNotFound()
        if item["claimed"]:
            raise web.HTTPConflict()
        token = store.issue_session(item["account_id"])
        item["claimed"] = True
        return web.json_response({"claimed": True, "token": token,
                                  "expiresIn": 30 * 86400},
                                 headers={"Cache-Control": "no-store"})

    async def poll_pairing(request):
        item = pending_pairing(request.match_info["pair_id"])
        secret = request.headers.get("X-Ime-Pair-Secret", "")
        if not item or len(secret) > 128 or not hmac.compare_digest(
                item["poll_hash"], digest(store.secret, "poll:" + secret)):
            raise web.HTTPNotFound()
        if not item["claimed"]:
            return web.json_response({"status": "pending"}, status=202,
                                     headers={"Cache-Control": "no-store"})
        del pairings[request.match_info["pair_id"]]
        return web.json_response({"status": "claimed"},
                                 headers={"Cache-Control": "no-store"})

    async def health(_request):
        return web.json_response({"ok": True})

    async def pairing_page(request):
        pair_id = request.match_info["pair_id"]
        if not re.fullmatch(r"[A-Za-z0-9_-]{16,80}", pair_id):
            raise web.HTTPNotFound()
        page = """<!doctype html><html lang="zh-CN"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>连接专注输入法</title><main><h1>连接专注输入法</h1>
<p>请在手机上点击下方按钮，授权这台设备使用同一个账号。</p>
<a id="open" href="#">打开专注输入法</a>
<p id="status"></p></main><script>
const [secret, key] = location.hash.slice(1).split('.');
const id = location.pathname.split('/').pop();
const target = 'focusime://pair?base=' + encodeURIComponent(location.origin) +
  '&id=' + encodeURIComponent(id) + '&secret=' + encodeURIComponent(secret) +
  (key ? '&key=' + encodeURIComponent(key) : '');
if (!/^[A-Za-z0-9_-]{32,128}$/.test(secret) ||
    (key && !/^[A-Za-z0-9_-]{43}$/.test(key))) {
  document.querySelector('#status').textContent = '二维码已失效，请重新生成。';
  document.querySelector('#open').hidden = true;
} else {
  document.querySelector('#open').href = target;
}
</script></html>"""
        return web.Response(text=page, content_type="text/html",
                            headers={"Cache-Control": "no-store",
                                     "Referrer-Policy": "no-referrer"})

    app.router.add_post("/ime/sync/v1/auth/request-code", request_code)
    app.router.add_post("/ime/sync/v1/auth/verify-code", verify_code)
    app.router.add_post("/ime/sync/v1/auth/refresh", refresh_session)
    app.router.add_get("/ime/sync/v1/learning", get_learning)
    app.router.add_put("/ime/sync/v1/devices/{device_id}/learning", put_learning)
    app.router.add_get("/ime/sync/v1/knowledge", get_knowledge)
    app.router.add_get("/ime/sync/v1/mature-learning", mature_learning)
    app.router.add_put("/ime/sync/v1/mature-learning", mature_learning)
    app.router.add_get("/ime/sync/v1/rime-learning", rime_learning)
    app.router.add_put("/ime/sync/v1/rime-learning", rime_learning)
    app.router.add_get("/ime/sync/v1/clipboard", clipboard)
    app.router.add_put("/ime/sync/v1/clipboard", clipboard)
    app.router.add_put("/ime/sync/v1/knowledge", put_knowledge)
    app.router.add_get("/ime/sync/v1/transfer/devices", get_transfer_devices)
    app.router.add_put("/ime/sync/v1/transfer/devices/{device_id}", put_transfer_device)
    app.router.add_delete("/ime/sync/v1/transfer/devices/{device_id}", delete_transfer_device)
    app.router.add_post("/ime/sync/v1/pairings", create_pairing)
    app.router.add_post("/ime/sync/v1/pairings/{pair_id}/claim", claim_pairing)
    app.router.add_get("/ime/sync/v1/pairings/{pair_id}", poll_pairing)
    app.router.add_get("/ime/sync/pair/{pair_id}", pairing_page)
    app.router.add_get("/ime/sync/health", health)
    return app


def main():
    secret = os.environ.get("IME_SYNC_SECRET", "").encode()
    if len(secret) < 32:
        raise RuntimeError("IME_SYNC_SECRET must be at least 32 bytes")
    test_mode = os.environ.get("IME_SYNC_TEST_MODE") == "1"
    single_user = os.environ.get("IME_SYNC_AUTH_MODE") == "single-user"
    if test_mode and single_user:
        raise RuntimeError("choose one account mode")
    path = Path(os.environ.get("IME_SYNC_DATABASE", "/data/ime-sync.sqlite"))
    store = Store(path, secret)
    if len(sys.argv) == 2 and sys.argv[1] == "bootstrap":
        if not single_user:
            raise RuntimeError("bootstrap requires single-user mode")
        print(store.issue_session(store.ensure_single_user_account()))
        return
    if len(sys.argv) != 1:
        raise RuntimeError("unknown command")
    if test_mode:
        test_token = os.environ.get("IME_SYNC_TEST_TOKEN", "")
        if len(test_token) < 32:
            raise RuntimeError("IME_SYNC_TEST_TOKEN must be at least 32 characters")
        def sender(_phone, _code):
            raise RuntimeError("SMS registration is disabled in test mode")
    elif single_user:
        store.ensure_single_user_account()
        test_token = None
        def sender(_phone, _code):
            raise RuntimeError("SMS registration is disabled in single-user mode")
    else:
        from sms_tencent import TencentSmsSender
        test_token = None
        sender = TencentSmsSender.from_environment()
    app = create_app(store, sender, test_token=test_token,
                     sms_enabled=not (test_mode or single_user))
    web.run_app(app, host=os.environ.get("IME_SYNC_HOST", "127.0.0.1"), port=8768)


if __name__ == "__main__":
    main()
