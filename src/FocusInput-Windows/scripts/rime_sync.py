"""Encrypted Rime membership sync. Shared strength is a capped maximum, never a sum."""
import base64
import json
import os
import re
import unicodedata

from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.hashes import SHA256
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

PATH = '/ime/sync/v1/rime-learning'
PREFIX = 'focus-rime-v1.'


def validate(doc):
    if not isinstance(doc, dict) or len(doc)>10000:
        raise ValueError('Invalid Rime document')
    for key, entry in doc.items():
        word, _, reading = key.partition('\t')
        if not (1 <= len(word) <= 64 and all(unicodedata.name(c, '').startswith('CJK UNIFIED IDEOGRAPH-') for c in word)
                and re.fullmatch('[a-z]{1,8}( [a-z]{1,8})*', reading)
                and len(reading.split()) == len(word)):
            raise ValueError('Invalid word or reading')
        if not isinstance(entry,list) or len(entry) not in (2,3) or type(entry[0]) is not bool:
            raise ValueError('Invalid membership')
        if len(entry)==3 and (type(entry[2]) is not int or not 0<=entry[2]<=32):
            raise ValueError('Invalid membership')
        clock = entry[1]
        if not isinstance(clock,dict) or len(clock)>64 or any(
                not re.fullmatch('[a-zA-Z0-9_-]{1,64}', d) or type(n) is not int or not 0<n<2**53
                for d,n in clock.items()):
            raise ValueError('Invalid deletion clock')


def uses(entry):
    if isinstance(entry,list) and len(entry)>=3 and type(entry[2]) is int and 0<=entry[2]<=32:
        return entry[2]
    return 1 if entry and entry[0] else 0


def change(doc, device, word, reading, present, strength=None):
    key = word+'\t'+reading
    previous = doc.get(key,[False,{},0])
    clock = dict(previous[1])
    if not present:
        clock[device] = clock.get(device,0)+1
        level = 0
    else:
        level = max(uses(previous), 1 if strength is None else int(strength))
        level = min(32, level)
    result = {**doc, key:[present,clock,level]}
    validate(result)
    return result


def merge(left,right):
    validate(left)
    validate(right)
    result = dict(left)
    for key,entry in right.items():
        active,b = entry[0],entry[1]
        old,a = left.get(key,[False,{}])[:2]
        clock = {d:max(a.get(d,0),b.get(d,0)) for d in a.keys()|b.keys()}
        # A re-learn is valid only if it observed every deletion.
        kept = (old and a==clock) or (active and b==clock)
        result[key] = [kept,clock,max(uses(left.get(key)),uses(right[key])) if kept else 0]
    validate(result)
    return result


async def sync(client, bearer, pairing_key, local):
    validate(local)
    if len(pairing_key)!=32:
        raise ValueError('Invalid pairing key')
    aad = PREFIX.encode()
    key = HKDF(algorithm=SHA256(), length=32, salt=None, info=aad).derive(pairing_key)
    cipher = AESGCM(key)
    headers = {'Authorization':'Bearer '+bearer}
    for _ in range(4):
        async with client.get(PATH,headers=headers,allow_redirects=False) as response:
            if response.status!=200:
                raise RuntimeError(f'Rime read HTTP {response.status}')
            data = await response.json()
        blob = data['blob']
        remote = {}
        if blob is not None:
            if not isinstance(blob,str) or not blob.startswith(PREFIX):
                raise ValueError('Unexpected payload')
            encoded = blob[len(PREFIX):]
            raw = base64.b64decode(encoded+'='*(-len(encoded)%4),altchars=b'-_',validate=True)
            remote = json.loads(cipher.decrypt(raw[:12],raw[12:],aad))
        elif data['revision']!=0:
            raise ValueError('Missing encrypted document')
        merged = merge(local,remote)
        if merged==remote:
            return merged
        plain = json.dumps(merged,ensure_ascii=False,separators=(',',':'),sort_keys=True).encode()
        nonce = os.urandom(12)
        sealed = nonce+cipher.encrypt(nonce,plain,aad)
        payload = PREFIX+base64.urlsafe_b64encode(sealed).decode().rstrip('=')
        if len(payload)>3000000:
            raise ValueError('Rime sync capacity reached')
        body = {'expectedRevision':data['revision'],'blob':payload}
        async with client.put(PATH,json=body,headers=headers,allow_redirects=False) as response:
            if response.status==200:
                return merged
            if response.status!=409:
                raise RuntimeError(f'Rime write HTTP {response.status}')
    raise RuntimeError('Rime revision conflict')
