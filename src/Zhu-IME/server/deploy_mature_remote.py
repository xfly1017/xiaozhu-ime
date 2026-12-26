"""Run on the existing IME host; preserve database and source before upgrade."""
from pathlib import Path
import shutil,subprocess,time
root=Path('/home/ubuntu/ime-sync')
stamp=time.strftime('%Y%m%d%H%M%S',time.gmtime())
source=root/'source/ime_sync.py'
pending=root/'source/ime_sync.py.pending-mature'
if not source.is_file() or not pending.is_file():raise RuntimeError('deployment source missing')
backup_code="import sqlite3; a=sqlite3.connect('/data/ime-sync.sqlite'); b=sqlite3.connect('/data/ime-sync-before-mature-"+stamp+".sqlite'); a.backup(b); b.close(); a.close()"
subprocess.run(['sudo','docker','exec','focus-ime-sync','python','-c',backup_code],check=True,capture_output=True)
saved=source.with_name('ime_sync.py.before-mature-'+stamp)
shutil.copy2(source,saved)
pending.replace(source)
try:
    subprocess.run(['python3',str(root/'update_mature_container.py')],check=True)
except Exception:
    shutil.copy2(saved,source)
    raise
print('Mature endpoint deployed; database and source backups retained on host')
