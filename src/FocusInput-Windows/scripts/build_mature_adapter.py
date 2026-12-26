"""Use the existing MSVC environment to build the isolated Windows adapter tests."""
import argparse
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT/'build-mature-adapter'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--tsf', action='store_true')
    parser.add_argument('--production', action='store_true')
    parser.add_argument('--x86', action='store_true')
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    current = (ROOT/'scripts/build_tsf_staged.bat').read_text(encoding='utf-8')
    environment = current.split('cd /d "%~dp0.."')[0]
    # Keep the existing SDK/CRT environment, without invoking its product build/install.
    content = environment + '''
cd /d "'''+str(ROOT)+'''"
set "CMAKE=%VSDIR%\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe"
"%CMAKE%" -S tools/mature_adapter -B build-mature-adapter/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="%VSDIR%/VC/Tools/MSVC/14.44.35207/bin/Hostx64/x64/cl.exe"
if errorlevel 1 exit /b %errorlevel%
"%CMAKE%" --build build-mature-adapter/native --clean-first
exit /b %errorlevel%
'''
    if args.tsf:
        content = environment + '''
cd /d "'''+str(ROOT)+'''"
set "CMAKE=%VSDIR%\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe"
"%CMAKE%" -S . -B build-mature-tsf -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="%VSDIR%/VC/Tools/MSVC/14.44.35207/bin/Hostx64/x64/cl.exe" -DCMAKE_RC_COMPILER="%SDKCMAKE%/bin/%SDKVER%/x64/rc.exe" -DCMAKE_MT="%SDKCMAKE%/bin/%SDKVER%/x64/mt.exe" -DFOCUS_ENABLE_MATURE_CORE=ON -DFOCUS_MATURE_SEPARATE_PROFILE=ON -DFOCUS_BUILD_TESTS=ON
if errorlevel 1 exit /b %errorlevel%
"%CMAKE%" --build build-mature-tsf --clean-first --target focus_tsf focus_tests focus_mobile_engine_tests focus_mature_engine_tests focus_tsf_com_tests focus_tsf_host_test focus-register focus_knowledge_crypto
exit /b %errorlevel%
'''
    if args.production:
        if not args.tsf:
            parser.error('--production requires --tsf')
        content = content.replace('build-mature-tsf', 'build-mature-production')
        content = content.replace('-DFOCUS_MATURE_SEPARATE_PROFILE=ON', '-DFOCUS_MATURE_SEPARATE_PROFILE=OFF')
    if args.x86:
        if not args.production:
            parser.error('--x86 currently requires --production')
        current_x86 = (ROOT/'scripts/build_tsf_x86.bat').read_text(encoding='utf-8')
        environment_x86 = current_x86.split('cd /d "%~dp0.."')[0]
        content = environment_x86 + content[len(environment):]
        content = content.replace('build-mature-production', 'build-mature-production-x86')
        content = content.replace('bin/Hostx64/x64/cl.exe', 'bin/Hostx64/x86/cl.exe')
    command = BUILD/'build-native.cmd'
    command.write_text(content, encoding='ascii')
    log = BUILD/('tsf-build.log' if args.tsf else 'adapter-build.log')
    with log.open('w', encoding='utf-8') as output:
        run = subprocess.run(['cmd.exe', '/d', '/c', str(command)], cwd=ROOT, stdout=output, stderr=subprocess.STDOUT)
    print('BUILD_EXIT', run.returncode, 'LOG', str(log))
    if run.returncode == 0 and args.production:
        from transfer_bundle import copy_bundle
        folder = 'build-mature-production-x86' if args.x86 else 'build-mature-production'
        copy_bundle(ROOT/'build-transfer/dist/focus-quick-transfer', ROOT/folder/'bin/management')
    if run.returncode:
        print(log.read_text(encoding='utf-8', errors='replace')[-8000:])
    raise SystemExit(run.returncode)


if __name__ == '__main__':
    main()
