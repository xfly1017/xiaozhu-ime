@echo off
REM Build the real-session IME acceptance tool with local MSVC x64.
REM Avoids vcvars64.bat because reg.exe may be blocked in sandboxes.
set "MSVC=D:\dev\VS2022\VC\Tools\MSVC\14.44.35207"
set "KIT=C:\Program Files (x86)\Windows Kits\10"
set "KITVER=10.0.22621.0"
set "INCLUDE=%MSVC%\include;%KIT%\Include\%KITVER%\ucrt;%KIT%\Include\%KITVER%\um;%KIT%\Include\%KITVER%\shared;%KIT%\Include\%KITVER%\winrt;%KIT%\Include\%KITVER%\cppwinrt"
set "LIB=%MSVC%\lib\x64;%KIT%\Lib\%KITVER%\ucrt\x64;%KIT%\Lib\%KITVER%\um\x64"
set "PATH=%MSVC%\bin\Hostx64\x64;%PATH%"
cd /d D:\XiaozhuIME\src\XiaozhuIME
cl /nologo /std:c++17 /EHsc /O2 /DUNICODE /D_UNICODE /Fe:tools\ime_check.exe tools\ime_check.cpp imm32.lib ole32.lib user32.lib gdi32.lib advapi32.lib
exit /b %ERRORLEVEL%
