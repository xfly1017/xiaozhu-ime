"""Close only the Chrome process created by our synthetic probe launcher."""
import ctypes as C,json,re,subprocess,time,shutil
from ctypes import wintypes as W
from pathlib import Path
root=Path(__file__).resolve().parents[1]/'build-mature-adapter'
receipt=root/'chrome-ime-probe-launch.json'
if not receipt.exists():raise SystemExit('No synthetic Chrome launch receipt')
data=json.loads(receipt.read_text(encoding='utf-8'));pid=int(data['pid']);profile=Path(data['profile']).resolve()
if profile.parent!=root.resolve() or not re.fullmatch(r'chrome-ime-profile-[0-9a-f]{32}',profile.name):raise RuntimeError('Unexpected synthetic profile path')
k=C.WinDLL('kernel32',use_last_error=True)
k.OpenProcess.argtypes=[W.DWORD,W.BOOL,W.DWORD];k.OpenProcess.restype=W.HANDLE
k.CloseHandle.argtypes=[W.HANDLE]
k.GetExitCodeProcess.argtypes=[W.HANDLE,C.POINTER(W.DWORD)]
def active(process_id):
 process=k.OpenProcess(0x1000,False,process_id)
 if not process:return False
 try:
  code=W.DWORD()
  return bool(k.GetExitCodeProcess(process,C.byref(code))) and code.value==259
 finally:k.CloseHandle(process)
k.QueryFullProcessImageNameW.argtypes=[W.HANDLE,W.DWORD,W.LPWSTR,C.POINTER(W.DWORD)]
k.GetProcessTimes.argtypes=[W.HANDLE,C.POINTER(W.FILETIME),C.POINTER(W.FILETIME),C.POINTER(W.FILETIME),C.POINTER(W.FILETIME)]
handle=k.OpenProcess(0x1000,False,pid)
if handle and not active(pid):k.CloseHandle(handle);handle=None
if handle:
 try:
  path=C.create_unicode_buffer(32768);length=W.DWORD(len(path))
  if not k.QueryFullProcessImageNameW(handle,0,path,C.byref(length)) or Path(path.value).name.lower()!='chrome.exe':raise RuntimeError('Probe PID is not Chrome')
  created,exited,kernel,user=W.FILETIME(),W.FILETIME(),W.FILETIME(),W.FILETIME()
  if not k.GetProcessTimes(handle,C.byref(created),C.byref(exited),C.byref(kernel),C.byref(user)):raise RuntimeError('Cannot verify probe process age')
  timestamp=((created.dwHighDateTime<<32)|created.dwLowDateTime)/10000000-11644473600
  if abs(timestamp-receipt.stat().st_mtime)>10:raise RuntimeError('Probe PID no longer belongs to this launch')
 finally:k.CloseHandle(handle)
 result=subprocess.run(['taskkill.exe','/PID',str(pid),'/T'],capture_output=True) if active(pid) else subprocess.CompletedProcess([],0)
 if result.returncode:
  # This PID and launch time were verified above; its profile contains only
  # our synthetic fixture. Never apply this fallback to a user's browser.
  result=subprocess.run(['taskkill.exe','/PID',str(pid),'/T','/F'],capture_output=True)
  if result.returncode:raise RuntimeError('Cannot stop the verified synthetic Chrome process')
 for _ in range(20):
  if not active(pid):break
  time.sleep(.2)
 else:raise RuntimeError('Synthetic Chrome is still exiting; profile retained')
if profile.exists():shutil.rmtree(profile)
(root/'chrome-ime-probe.html').unlink(missing_ok=True)
receipt.unlink(missing_ok=True)
print('Synthetic Chrome window and its isolated test profile removed')
