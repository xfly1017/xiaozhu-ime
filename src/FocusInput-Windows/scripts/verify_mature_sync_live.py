"""Bounded production-account checks; never print credentials or learned text."""
import hashlib,json,subprocess,sys
import xml.etree.ElementTree as ET
from pathlib import Path
import focus_sync,mature_learning_sync

def main():
    if '--staged' in sys.argv:
        runtime=Path(__file__).resolve().parents[1]/'build-mature-production/bin/resources/share/mature/runtime'
        mature_learning_sync.installed_runtime=lambda:runtime
    native=mature_learning_sync.local_native(focus_sync)
    before=native.export()
    mature_learning_sync.sync(focus_sync,focus_sync.refreshed_token())
    after=native.export()
    mature_learning_sync.sync(focus_sync,focus_sync.refreshed_token())
    repeated=native.export()
    _,remote=focus_sync.request('GET','/ime/sync/v1/mature-learning',focus_sync.refreshed_token())
    blob=remote['blob'];encoded=blob.removeprefix('focus-mature-v1.')
    import base64
    decoded=mature_learning_sync.crypto(focus_sync,'decrypt',base64.urlsafe_b64decode(encoded+'='*(-len(encoded)%4)))
    checks={'idempotent-repeated-live-sync':after==repeated,'encrypted-cloud-matches-local':decoded==repeated,
            'server-revision-positive':remote['revision']>0}
    report={'checks':checks,'beforeBytes':len(before),'afterBytes':len(after),'cloudRevision':remote['revision'],
            'localDigest':hashlib.sha256(repeated).hexdigest(),'scope':'staged runtime' if '--staged' in sys.argv else 'installed runtime'}
    out=Path(__file__).resolve().parents[1]/'build-mature-adapter/mature-sync-live.json'
    out.write_text(json.dumps(report,indent=2),encoding='utf-8');print(json.dumps(report,indent=2))
    if not all(checks.values()):raise SystemExit(1)
    task=subprocess.run(['schtasks.exe','/Query','/TN','FocusInput Learning Sync','/XML'],capture_output=True)
    if task.returncode==0:
        raw=task.stdout
        text=raw.decode('utf-16') if raw.startswith((b'\xff\xfe',b'\xfe\xff')) else raw.decode('utf-8-sig',errors='replace')
        root=ET.fromstring(text);ns={'t':'http://schemas.microsoft.com/windows/2004/02/mit/task'}
        for node in root.findall('.//t:Exec',ns):print('Scheduled sync:',node.findtext('t:Command',namespaces=ns),node.findtext('t:Arguments',namespaces=ns))

if __name__=='__main__':main()
