"""Read only IME module paths in named hosts; no editor, URL or command-line reads."""
import ctypes as C,json
from ctypes import wintypes as W
from pathlib import Path
k=C.WinDLL('kernel32',use_last_error=True)
class Process(C.Structure):
 _fields_=[('dwSize',W.DWORD),('cntUsage',W.DWORD),('th32ProcessID',W.DWORD),('th32DefaultHeapID',C.c_size_t),('th32ModuleID',W.DWORD),('cntThreads',W.DWORD),('th32ParentProcessID',W.DWORD),('pcPriClassBase',W.LONG),('dwFlags',W.DWORD),('szExeFile',W.WCHAR*260)]
class Module(C.Structure):
 _fields_=[('dwSize',W.DWORD),('th32ModuleID',W.DWORD),('th32ProcessID',W.DWORD),('GlblcntUsage',W.DWORD),('ProccntUsage',W.DWORD),('modBaseAddr',C.c_void_p),('modBaseSize',W.DWORD),('hModule',W.HMODULE),('szModule',W.WCHAR*256),('szExePath',W.WCHAR*260)]
k.CreateToolhelp32Snapshot.argtypes=[W.DWORD,W.DWORD];k.CreateToolhelp32Snapshot.restype=W.HANDLE
k.CloseHandle.argtypes=[W.HANDLE]
for name,typ in [('Process32FirstW',Process),('Process32NextW',Process),('Module32FirstW',Module),('Module32NextW',Module)]:
 f=getattr(k,name);f.argtypes=[W.HANDLE,C.POINTER(typ)];f.restype=W.BOOL
snapshot=k.CreateToolhelp32Snapshot(2,0);p=Process();p.dwSize=C.sizeof(p);rows=[];counts={}
try:
 ok=k.Process32FirstW(snapshot,C.byref(p))
 while ok:
  name=p.szExeFile.lower()
  if name in ['chrome.exe','wechat.exe','weixin.exe','ctfmon.exe']:
   counts[name]=counts.get(name,0)+1
   handle=k.CreateToolhelp32Snapshot(0x18,p.th32ProcessID)
   if handle!=C.c_void_p(-1).value:
    try:
     m=Module();m.dwSize=C.sizeof(m);found=[];more=k.Module32FirstW(handle,C.byref(m))
     while more:
      if m.szModule.lower().startswith('focus_tsf') or m.szModule.lower() in ['libmature_session_bridge.dll','libimepinyin.dll']:
       found.append({'module':m.szModule,'path':m.szExePath,'base':m.modBaseAddr})
      more=k.Module32NextW(handle,C.byref(m))
     if found:rows.append({'process':name,'pid':p.th32ProcessID,'modules':found})
    finally:k.CloseHandle(handle)
  ok=k.Process32NextW(snapshot,C.byref(p))
finally:k.CloseHandle(snapshot)
report={'processCounts':counts,'loadedImeModules':rows}
(Path(__file__).resolve().parents[1]/'build-mature-adapter/host-ime-modules.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
