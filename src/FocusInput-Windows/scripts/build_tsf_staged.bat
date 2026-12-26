@echo off
rem Build an update without overwriting a TSF DLL loaded by another process.
setlocal
set "BUILDDIR=%~1"
if "%BUILDDIR%"=="" set "BUILDDIR=build-core-release"
set "VSDIR=D:\dev\VS2022"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKCMAKE=C:/Program Files (x86)/Windows Kits/10"
set "SDKVER=10.0.26100.0"
set "PATH=%VSDIR%\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64;%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%SDK%\bin\%SDKVER%\x64;%PATH%"
set "INCLUDE=%VSDIR%\VC\Tools\MSVC\14.44.35207\include;%SDK%\Include\%SDKVER%\ucrt;%SDK%\Include\%SDKVER%\um;%SDK%\Include\%SDKVER%\shared;%SDK%\Include\%SDKVER%\winrt;%SDK%\Include\%SDKVER%\cppwinrt"
set "LIB=%VSDIR%\VC\Tools\MSVC\14.44.35207\lib\x64;%SDK%\Lib\%SDKVER%\ucrt\x64;%SDK%\Lib\%SDKVER%\um\x64"

cd /d "%~dp0.."
set "CMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
"%CMAKE%" -S . -B "%BUILDDIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="%VSDIR%\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe" -DCMAKE_RC_COMPILER="%SDKCMAKE%/bin/%SDKVER%/x64/rc.exe" -DCMAKE_MT="%SDKCMAKE%/bin/%SDKVER%/x64/mt.exe" -DFOCUS_ENABLE_MATURE_CORE=ON -DFOCUS_MATURE_SEPARATE_PROFILE=OFF -DFOCUS_BUILD_TESTS=ON
if errorlevel 1 exit /b %errorlevel%
rem Rebuild all consumers: localized MSVC header dependency tracking is unreliable.
"%CMAKE%" --build "%BUILDDIR%" --clean-first --target focus_tsf focus-register focus_mature_engine_tests focus_tests focus_mobile_engine_tests focus_tsf_com_tests focus_tsf_engine_probe focus_tsf_host_test focus_manual_ime_host focus_core_merge focus_knowledge_crypto
if errorlevel 1 exit /b %errorlevel%
if not exist "%BUILDDIR%\bin\focus_tsf.dll" exit /b 3
if not exist "%BUILDDIR%\bin\resources\share\focus_aosp.dict.yaml" exit /b 6
if not exist "%BUILDDIR%\bin\resources\share\focus_general.dict.yaml" exit /b 7
if not exist "%BUILDDIR%\bin\resources\share\focus_shared.dict.yaml" exit /b 8
exit /b 0
