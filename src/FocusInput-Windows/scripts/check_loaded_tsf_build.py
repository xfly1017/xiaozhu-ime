"""Compare PE build metadata in loaded modules without reading editor contents."""
import ctypes as c
from ctypes import wintypes as w
import struct
import sys
from pathlib import Path
k=c.WinDLL('kernel32',use_last_error=True)
k.OpenProcess.argtypes=[w.DWORD,w.BOOL,w.DWORD];k.OpenProcess.restype=w.HANDLE
k.ReadProcessMemory.argtypes=[w.HANDLE,c.c_void_p,c.c_void_p,c.c_size_t,c.POINTER(c.c_size_t)]
k.CloseHandle.argtypes=[w.HANDLE]
def metadata(data):
    offset=struct.unpack_from('<I',data,60)[0]
    return {'timestamp':struct.unpack_from('<I',data,offset+8)[0], 'image_size':struct.unpack_from('<I',data,offset+80)[0]}
arguments = sys.argv[1:]
if not arguments or len(arguments) % 2:
    raise SystemExit('usage: check_loaded_tsf_build.py <pid> <module-base> [<pid> <module-base> ...]')
for pid,base in [(int(arguments[i]),int(arguments[i+1])) for i in range(0,len(arguments),2)]:
    handle=k.OpenProcess(0x410,False,pid)
    if not handle: raise c.WinError(c.get_last_error())
    try:
        data=c.create_string_buffer(1024);read=c.c_size_t()
        if not k.ReadProcessMemory(handle,base,data,len(data),c.byref(read)):raise c.WinError(c.get_last_error())
        current=metadata(data.raw)
        matches=[]
        for path in Path('C:/Program Files/FocusInput').glob('focus_tsf*.dll'):
            with path.open('rb') as stream: header=stream.read(1024)
            if metadata(header)==current:matches.append(path.name)
        print(pid,current,'matching build metadata:',matches)
    finally:k.CloseHandle(handle)
