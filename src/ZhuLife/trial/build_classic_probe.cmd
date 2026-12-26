@echo off
call D:\dev\VS2022\Common7\Tools\VsDevCmd.bat -arch=x64 -no_logo
cd /d "%~dp0..\.work-weasel"
set "SRC=%~dp0..\..\FocusInput-Windows\src"
cl /nologo /utf-8 /std:c++17 /EHsc /MT /DUNICODE /D_UNICODE /DFOCUS_ENABLE_LOGGING=0 /DFOCUS_TEST_NO_SHOW /Iinclude /IWeaselTSF /I%SRC% /I%~dp0..\..\FocusInput-Windows\.deps\boost_1_87_0 ..\trial\probe_classic.cpp %SRC%\ui\CandidateWindow.cpp %SRC%\ui\CandidateListViewModel.cpp %SRC%\common\Logger.cpp msbuild\Release\x64\WeaselIPC.lib user32.lib gdi32.lib advapi32.lib shell32.lib ole32.lib shlwapi.lib /link /LIBPATH:%~dp0..\..\FocusInput-Windows\.deps\boost_1_87_0\stage\lib
