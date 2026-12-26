"""Durable Rime state for one paired installation. No credentials stored."""
from contextlib import contextmanager
import json
import os
import sqlite3

from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.hashes import SHA256
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

from rime_sync import change, merge, sync, validate


class RimeState:
    def __init__(self, path, pairing_key):
        if len(pairing_key) != 32:
            raise ValueError('Expected a 32-byte pairing key')
        self.path = path
        self.key = pairing_key
        material = HKDF(algorithm=SHA256(), length=64, salt=None,
                        info=b'focus-rime-local-v1').derive(pairing_key)
        self.scope = material[:32]
        self.cipher = AESGCM(material[32:])
        with self._transaction() as db:
            db.execute('CREATE TABLE IF NOT EXISTS rime_state(scope BLOB PRIMARY KEY, sealed BLOB NOT NULL)')
            if not db.execute('SELECT 1 FROM rime_state WHERE scope=?',(self.scope,)).fetchone():
                self._save(db, dict(device=os.urandom(16).hex(), local={}, acknowledged={}, applied={}))

    @contextmanager
    def _transaction(self):
        db = sqlite3.connect(self.path, timeout=5)
        try:
            with db:
                db.execute('BEGIN IMMEDIATE')
                yield db
        finally:
            db.close()

    def _load(self, db):
        row = db.execute('SELECT sealed FROM rime_state WHERE scope=?',(self.scope,)).fetchone()
        if not row:
            raise RuntimeError('Missing paired Rime state')
        raw = row[0]
        return json.loads(self.cipher.decrypt(raw[:12], raw[12:], self.scope))

    def _save(self, db, state):
        nonce = os.urandom(12)
        plain = json.dumps(state,ensure_ascii=False,separators=(',',':')).encode()
        sealed = nonce + self.cipher.encrypt(nonce, plain, self.scope)
        db.execute('INSERT OR REPLACE INTO rime_state VALUES(?,?)',(self.scope,sealed))

    def read(self):
        with self._transaction() as db:
            return self._load(db)

    def record(self, word, reading, present):
        # Only call for confirmed local edits, never for a replayed snapshot.
        with self._transaction() as db:
            state = self._load(db)
            doc = change(state['local'], state['device'], word, reading, present)
            state['local'] = doc
            key = word+'\t'+reading
            state['applied'][key] = doc[key]
            self._save(db,state)

    def observe(self, counts, echo=()):
        """Baseline the first snapshot, then capture only changes made locally."""
        echoed = set(echo)
        with self._transaction() as db:
            state = self._load(db)
            before = state.get('counts',counts)
            for key,count in counts.items():
                if key in echoed or before.get(key)==count:
                    continue
                present = count>0
                current = state['local'].get(key)
                if current and current[0]==present:
                    if present and count>before.get(key,0):
                        word,reading = key.split('\t')
                        state['local'] = change(state['local'],state['device'],word,reading,True,min(32,count))
                        state['applied'][key] = state['local'][key]
                    else:
                        state['applied'][key] = current
                    continue
                if not present and not current:
                    continue
                if present and before.get(key,0)>0 and not current:
                    continue
                word,reading = key.split('\t')
                strength = min(32,count) if present else None
                state['local'] = change(state['local'],state['device'],word,reading,present,strength)
                state['applied'][key] = state['local'][key]
            state['counts'] = counts
            self._save(db,state)

    def confirm_applied(self, entries):
        validate(entries)
        with self._transaction() as db:
            state = self._load(db)
            for key,value in entries.items():
                if state['local'].get(key) == value:
                    state['applied'][key] = value
            self._save(db,state)

    async def exchange(self, client, bearer):
        before = self.read()
        remote = await sync(client,bearer,self.key,before['local'])
        with self._transaction() as db:
            state = self._load(db)
            if state['acknowledged'] == before['acknowledged']:
                state['acknowledged'] = remote
            state['local'] = merge(state['local'],remote)
            self._save(db,state)
            return state['local']
