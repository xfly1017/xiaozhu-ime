"""Encrypted CAS transport; merge semantics live in the shared native bridge."""
import base64,ctypes,json,os,subprocess,time,urllib.error,winreg
from pathlib import Path

class NativeLearning:
    def __init__(self, runtime: Path, folder: Path):
        self.directory=os.add_dll_directory(str(runtime))
        self.dll=ctypes.CDLL(str(runtime/'libmature_session_bridge.dll'))
        self.folder=str(folder).encode('utf-8')
        self.dll.fm_learning_export.argtypes=[ctypes.c_char_p,ctypes.c_void_p,ctypes.c_size_t]
        self.dll.fm_learning_export.restype=ctypes.c_size_t
        self.dll.fm_learning_merge.argtypes=[ctypes.c_char_p,ctypes.c_char_p]
        self.dll.fm_learning_merge.restype=ctypes.c_int
        self.dll.fm_learning_forget.argtypes=[ctypes.c_char_p]*3
        self.dll.fm_learning_forget.restype=ctypes.c_int
    def export(self):
        for _ in range(3):
            size=self.dll.fm_learning_export(self.folder,None,0)
            if not size or size>2*1024*1024+1:raise RuntimeError('mature learning export failed')
            output=ctypes.create_string_buffer(size)
            if self.dll.fm_learning_export(self.folder,output,size)==size:return output.value
        raise RuntimeError('mature learning changed during export')
    def merge(self,plain):
        if not self.dll.fm_learning_merge(self.folder,plain):raise RuntimeError('mature learning merge failed')
    def forget(self,word,reading):
        if not self.dll.fm_learning_forget(self.folder,word.encode(),reading.encode()):raise RuntimeError('mature learning delete failed')

def installed_runtime():
    path=r'SOFTWARE\Classes\CLSID\{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}\InprocServer32'
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER,path,0,winreg.KEY_READ|winreg.KEY_WOW64_64KEY) as key:
        binary=Path(winreg.QueryValueEx(key,'')[0])
    return binary.parent/'resources/share/mature/runtime'

def local_native(owner):
    return NativeLearning(installed_runtime(),owner.ROOT/'mature-test-v1/mature-local')

def state(owner,query=''):
    native=local_native(owner);document=native.export().decode('utf-8');words=set()
    for line in document.splitlines()[1:]:
        fields=line.split('\t')
        if len(fields)==7 and fields[0]=='W':words.add((bytes.fromhex(fields[1]).decode('utf-8'),fields[2]))
    matches=sorted((word,reading) for word,reading in words if query in word or query in reading)
    try:status=json.loads((owner.ROOT/'mature-sync-status.json').read_text(encoding='utf-8'))
    except (FileNotFoundError,ValueError):status={}
    return {'bytes':len(document.encode()),'total':len(words),'matched':len(matches),
            'items':[{'word':word,'reading':reading} for word,reading in matches[:100]],'status':status,
            'learningEnabled':not (Path(os.fsdecode(native.folder))/'learning-disabled').exists(),
            'syncEnabled':not (owner.ROOT/'mature-sync-disabled').exists()}

def crypto(owner, mode, payload, *, mature=True):
    key = owner.knowledge_key()
    if mode not in ('encrypt', 'decrypt'):
        raise ValueError('invalid crypto operation')
    if len(key) != 32 or len(key) + len(payload) > 3 * 1024 * 1024:
        raise ValueError('invalid sync crypto input')
    if mode == 'decrypt' and len(payload) < 28:
        raise ValueError('invalid sync ciphertext')
    try:
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    except ImportError:
        helper = owner.APP / 'focus_knowledge_crypto.exe'
        try:
            installed = installed_runtime().parents[3] / helper.name
        except FileNotFoundError:
            installed = helper
        if installed.is_file():
            helper = installed
        args = [str(helper), mode]
        if mature:
            args.append('--mature')
        return subprocess.run(args, executable=str(helper), cwd=helper.parent, input=key + payload,
                              capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW,
                              check=True, timeout=30).stdout
    cipher = AESGCM(key)
    aad = b'focus-mature-v1' if mature else b'focus-knowledge-v1'
    if mode == 'decrypt':
        return cipher.decrypt(payload[:12], payload[12:], aad)
    nonce = os.urandom(12)
    return nonce + cipher.encrypt(nonce, payload, aad)


def sync(owner,bearer):
    status=owner.ROOT/'mature-sync-status.json'
    if (owner.ROOT/'mature-sync-disabled').exists():return
    try:
        if not owner.KNOWLEDGE_KEY.exists():raise RuntimeError('pairing encryption key unavailable')
        native=NativeLearning(installed_runtime(),owner.ROOT/'mature-test-v1/mature-local')
        for _ in range(4):
            _,remote=owner.request('GET','/ime/sync/v1/mature-learning',bearer)
            blob=remote.get('blob')
            if blob is not None:
                if not isinstance(blob,str) or not blob.startswith('focus-mature-v1.'):raise ValueError('invalid mature encryption format')
                encoded=blob.removeprefix('focus-mature-v1.')
                plain=crypto(owner,'decrypt',base64.urlsafe_b64decode(encoded+'='*(-len(encoded)%4)))
                native.merge(plain)
            else:plain=None
            local=native.export()
            if local==plain:break
            sealed=crypto(owner,'encrypt',local)
            payload='focus-mature-v1.'+base64.urlsafe_b64encode(sealed).rstrip(b'=').decode('ascii')
            try:
                owner.request('PUT','/ime/sync/v1/mature-learning',bearer,{'expectedRevision':remote['revision'],'blob':payload})
                break
            except urllib.error.HTTPError as error:
                if error.code!=409:raise
        else:raise RuntimeError('mature learning sync busy; retry later')
        owner.write_atomic(status,json.dumps({'ok':True,'lastSuccess':int(time.time()),'bytes':len(local)}).encode())
    except Exception as error:
        owner.write_atomic(status,json.dumps({'ok':False,'error':type(error).__name__,'updated':int(time.time())}).encode())
        raise
