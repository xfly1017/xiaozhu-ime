"""Download a pinned official model snapshot; no inference or user data upload."""
import hashlib,json,time,urllib.request
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
REPO='Qwen/Qwen3-0.6B-Base'
out=ROOT/'build/qwen3-0.6b-base';out.mkdir(parents=True,exist_ok=True)
manifest=out/'download-manifest.json'
if manifest.exists():
 info=json.loads(manifest.read_text(encoding='utf-8'))
else:
 with urllib.request.urlopen(f'https://huggingface.co/api/models/{REPO}?blobs=true',timeout=45) as response:info=json.load(response)
 manifest.write_text(json.dumps(info,ensure_ascii=False,indent=2),encoding='utf-8')
revision=info['sha'];print('revision',revision,flush=True)
names={'config.json','generation_config.json','tokenizer.json','tokenizer_config.json','vocab.json','merges.txt','model.safetensors','LICENSE','README.md'}
for item in info['siblings']:
 name=item['rfilename']
 if name not in names:continue
 target=out/name;expected=item.get('lfs',{}).get('sha256');size=item.get('size')
 if target.exists() and (size is None or target.stat().st_size==size):
  if not expected or hashlib.file_digest(target.open('rb'),'sha256').hexdigest()==expected:
   print('verified',name,target.stat().st_size,flush=True);continue
 partial=target.with_suffix(target.suffix+'.partial')
 for attempt in range(4):
  offset=partial.stat().st_size if partial.exists() else 0
  request=urllib.request.Request(f'https://huggingface.co/{REPO}/resolve/{revision}/{name}',headers={'Range':f'bytes={offset}-'} if offset else {})
  try:
   with urllib.request.urlopen(request,timeout=45) as response:
    append=offset>0 and response.status==206
    with partial.open('ab' if append else 'wb') as stream:
     last=time.monotonic()
     while block:=response.read(1024*1024):
      stream.write(block)
      if time.monotonic()-last>15:
       print('download',name,stream.tell(),'/',size,flush=True);last=time.monotonic()
   if size and partial.stat().st_size!=size:raise ValueError('size mismatch')
   if expected and hashlib.file_digest(partial.open('rb'),'sha256').hexdigest()!=expected:raise ValueError('checksum mismatch')
   partial.replace(target);print('downloaded',name,target.stat().st_size,flush=True);break
  except Exception as error:
   print('retry',name,attempt+1,type(error).__name__,flush=True)
   if attempt==3:raise
print('official model snapshot ready',flush=True)
