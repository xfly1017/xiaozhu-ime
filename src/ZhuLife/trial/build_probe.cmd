@echo off
call D:\dev\VS2022\Common7\Tools\VsDevCmd.bat -arch=x64 -no_logo
cd /d "%~dp0..\.work-weasel"
set "LIB=%CD%\msbuild\Release\x64;%LIB%"
cl /nologo /utf-8 /std:c++17 /EHsc /MT /DUNICODE /D_UNICODE /DNOMINMAX /Iinclude /I%~dp0..\..\FocusInput-Windows\.deps\boost_1_87_0 ..\trial\probe_weasel.cpp msbuild\Release\x64\WeaselIPC.lib user32.lib advapi32.lib shell32.lib ole32.lib shlwapi.lib /link /LIBPATH:%~dp0..\..\FocusInput-Windows\.deps\boost_1_87_0\stage\lib
