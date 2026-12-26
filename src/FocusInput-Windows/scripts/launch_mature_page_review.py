from pathlib import Path
import subprocess
root=Path(__file__).resolve().parents[1]
process=subprocess.Popen([str(root/'.venv-transfer/Scripts/pythonw.exe'),str(root/'scripts/preview_mature_learning_page.py')],cwd=root)
print('Started staged management review PID',process.pid)
