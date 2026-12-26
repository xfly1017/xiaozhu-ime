"""Build the cached Apache-2.0 PinyinIME reference for Android arm64."""
import subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
reference = root / "build" / "reference-pinyinime" / "jni"
compiler = Path(r"D:\dev\android-sdk\ndk\27.0.12077973\toolchains\llvm\prebuilt\windows-x86_64\bin\clang++.exe")
sources = [str(path) for path in (reference / "share").glob("*.cpp")]
shim = root / "build" / "aosp_probe_include" / "cutils"
shim.mkdir(parents=True, exist_ok=True)
(shim / "log.h").write_text("#pragma once\n", encoding="utf-8")
subprocess.run([str(compiler), "--target=aarch64-linux-android26", "-std=c++11", "-O2", "-static-libstdc++",
                "-I", str(shim.parent), "-I", str(reference / "include"), str(root / "tools" / "aosp_reference_probe.cpp"),
                *sources, "-o", str(root / "build" / "aosp_reference_probe")], check=True)
