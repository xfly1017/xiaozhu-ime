"""Read-only TSF registration and loaded-module audit (Windows, 64-bit Python).

Exit 0: inspected modules match registration; 2: stale modules; 3: bad registration.
This checks deployment only, not keyboard/composition compatibility.
"""

import argparse
import ctypes
from ctypes import wintypes
import json
import os
import sys
import winreg


CLSID = "{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}"
KEY = rf"SOFTWARE\Classes\CLSID\{CLSID}\InprocServer32"


def normalized(path):
    return os.path.normcase(os.path.abspath(path))


def registrations():
    result = {}
    for name, hive in (("HKLM", winreg.HKEY_LOCAL_MACHINE),
                       ("HKCU", winreg.HKEY_CURRENT_USER)):
        try:
            with winreg.OpenKey(hive, KEY, 0,
                                winreg.KEY_READ | winreg.KEY_WOW64_64KEY) as key:
                result[name] = winreg.QueryValueEx(key, "")[0]
        except FileNotFoundError:
            result[name] = None
    return result


def loaded_modules(expected):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    psapi = ctypes.WinDLL("psapi", use_last_error=True)
    kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    psapi.EnumProcesses.argtypes = [ctypes.POINTER(wintypes.DWORD),
                                   wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    psapi.EnumProcesses.restype = wintypes.BOOL
    psapi.EnumProcessModulesEx.argtypes = [wintypes.HANDLE,
        ctypes.POINTER(wintypes.HMODULE), wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD), wintypes.DWORD]
    psapi.EnumProcessModulesEx.restype = wintypes.BOOL
    psapi.GetModuleFileNameExW.argtypes = [wintypes.HANDLE, wintypes.HMODULE,
                                         wintypes.LPWSTR, wintypes.DWORD]
    psapi.GetModuleFileNameExW.restype = wintypes.DWORD
    size = 1024
    while True:
        pids = (wintypes.DWORD * size)()
        needed = wintypes.DWORD()
        if not psapi.EnumProcesses(pids, ctypes.sizeof(pids), ctypes.byref(needed)):
            raise ctypes.WinError(ctypes.get_last_error())
        if needed.value < ctypes.sizeof(pids):
            break
        size *= 2
    found, skipped = [], 0
    for pid in pids[:needed.value // ctypes.sizeof(wintypes.DWORD)]:
        if pid == 0:
            continue
        process = kernel.OpenProcess(0x0400 | 0x0010, False, pid)
        if not process:
            skipped += 1
            continue
        try:
            modules = (wintypes.HMODULE * 1024)()
            count = wintypes.DWORD()
            if not psapi.EnumProcessModulesEx(process, modules,
                    ctypes.sizeof(modules), ctypes.byref(count), 3):
                skipped += 1
                continue
            if count.value > ctypes.sizeof(modules):
                modules = (wintypes.HMODULE *
                           (count.value // ctypes.sizeof(wintypes.HMODULE)))()
                if not psapi.EnumProcessModulesEx(process, modules,
                        ctypes.sizeof(modules), ctypes.byref(count), 3):
                    skipped += 1
                    continue
            name = ctypes.create_unicode_buffer(32768)
            psapi.GetModuleFileNameExW(process, None, name, len(name))
            process_name = os.path.basename(name.value)
            for module in modules[:min(len(modules), count.value //
                                       ctypes.sizeof(wintypes.HMODULE))]:
                if not psapi.GetModuleFileNameExW(process, module, name, len(name)):
                    continue
                path = name.value
                if os.path.basename(path).lower() == "focus_tsf.dll":
                    found.append({"pid": pid, "process": process_name,
                                  "dll": path,
                                  "matches_registered": bool(expected) and
                                  normalized(path) == normalized(expected)})
        finally:
            kernel.CloseHandle(process)
    return found, skipped


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    if ctypes.sizeof(ctypes.c_void_p) != 8:
        parser.error("Run this audit with 64-bit Python.")
    registered = registrations()
    expected = registered["HKCU"] or registered["HKLM"]
    coherent = bool(expected) and os.path.isfile(expected) and all(
        path is None or normalized(path) == normalized(expected)
        for path in registered.values())
    modules, skipped = loaded_modules(expected)
    stale = [entry for entry in modules if not entry["matches_registered"]]
    status = "registration_invalid" if not coherent else (
        "stale_modules_loaded" if stale else "inspected_modules_match")
    result = {"status": status, "registration": registered,
              "loaded_modules": modules, "uninspected_process_count": skipped,
              "compatibility_verified": False}
    if args.json:
        print(json.dumps(result, ensure_ascii=True, indent=2))
    else:
        print("Deployment:", status)
        for hive, path in registered.items():
            print(f"{hive}: {path}")
        for entry in modules:
            state = "CURRENT" if entry["matches_registered"] else "STALE"
            print(f"{state} pid={entry['pid']} {entry['process']}: {entry['dll']}")
        print(f"Uninspected processes: {skipped}")
        print("This audit does not verify typing or composition compatibility.")
    return 3 if not coherent else (2 if stale else 0)


if __name__ == "__main__":
    sys.exit(main())
