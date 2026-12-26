"""Build-time verification of the installed management executable archive."""
import sys
from pathlib import Path
from PyInstaller.archive.readers import CArchiveReader

path = Path(sys.argv[1])
archive = CArchiveReader(str(path))
for name in archive.toc:
    archive.extract(name)
print('PASS embedded archive and entries:', len(archive.toc))
for name in ('python313.dll', 'base_library.zip', 'file_page.html'):
    assert (path.parent / 'transfer-runtime' / name).is_file(), name
print('PASS required runtime files')
