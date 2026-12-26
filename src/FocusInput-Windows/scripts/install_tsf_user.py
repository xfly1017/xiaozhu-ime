"""Install the shared-core TSF for the current Windows user."""

from __future__ import annotations

import argparse
import os
import shutil
import time
import winreg
from pathlib import Path
from transfer_bundle import copy_bundle, validate_bundle


CLSID = "{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", default="build-core-release")
    parser.add_argument("--ime-only", action="store_true", help="leave the running file-transfer application unchanged")
    parser.add_argument("--allow-legacy", action="store_true")
    args = parser.parse_args()
    if not args.allow_legacy:
        raise SystemExit("小住已改用官方 Weasel。此脚本会注册旧版 TSF，默认不再执行。明确回退时才加 --allow-legacy。")
    root = Path(__file__).resolve().parents[1]
    source = root / args.build_dir / "bin"
    target = Path(os.environ["LOCALAPPDATA"]) / "FocusInput" / "app"
    required = ["focus_tsf.dll", "focus-register.exe", "focus_tsf_engine_probe.exe",
                 "focus_core_merge.exe", "focus_knowledge_crypto.exe", "focus.ico",
                 "focus-quick-transfer.exe"]
    if args.ime_only:
        required.remove("focus-quick-transfer.exe")
    else:
        validate_bundle(source)
    dictionaries = ["focus_aosp.dict.yaml", "focus_general.dict.yaml", "focus_shared.dict.yaml", "context-trigrams.tsv", "word-model.bin"]
    for name in required:
        if not (source / name).is_file():
            raise FileNotFoundError(source / name)
    for name in dictionaries:
        if not (source / "resources" / "share" / name).is_file():
            raise FileNotFoundError(source / "resources" / "share" / name)

    target.mkdir(parents=True, exist_ok=True)
    installed_dll = target / "focus_tsf.dll"
    if not args.ime_only:
        copy_bundle(source, target)
    for name in required:
        if name == "focus-quick-transfer.exe":
            continue
        destination = target / name
        try:
            shutil.copy2(source / name, destination)
        except PermissionError:
            if name != "focus_tsf.dll" or not destination.is_file():
                raise
            installed_dll = target / f"focus_tsf.{time.time_ns()}.dll"
            shutil.copy2(source / name, installed_dll)
    share = target / "resources" / "share"
    share.mkdir(parents=True, exist_ok=True)
    for name in dictionaries:
        shutil.copy2(source / "resources" / "share" / name, share / name)
    mature = source / 'resources/share/mature'
    if mature.is_dir():
        for file in mature.rglob('*'):
            if not file.is_file():
                continue
            destination = share / 'mature' / file.relative_to(mature)
            if destination.is_file() and destination.read_bytes() == file.read_bytes():
                continue
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(file, destination)

    key_path = f"SOFTWARE\\Classes\\CLSID\\{CLSID}\\InprocServer32"
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, key_path, 0, winreg.KEY_WRITE) as key:
        winreg.SetValueEx(key, "", 0, winreg.REG_SZ, str(installed_dll))
        winreg.SetValueEx(key, "ThreadingModel", 0, winreg.REG_SZ, "Apartment")
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path) as key:
        registered = winreg.QueryValueEx(key, "")[0]
    if registered != str(installed_dll):
        raise RuntimeError("COM registration did not match the copied DLL")
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER,
                            r"SOFTWARE\Microsoft\Windows\CurrentVersion\Run", 0,
                            winreg.KEY_WRITE) as key:
        protected = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'FocusInput/management/focus-quick-transfer.exe'
        receiver = protected if protected.is_file() else target / 'focus-quick-transfer.exe'
        winreg.SetValueEx(key, "FocusInputQuickTransfer", 0, winreg.REG_SZ,
                          f'"{receiver}" --service')
    print(f"Installed shared-core TSF: {registered}")
    from focus_sync import ensure_transfer_service
    if not ensure_transfer_service():
        print("Background receiver could not be started; check the transfer application installation")


if __name__ == "__main__":
    main()
