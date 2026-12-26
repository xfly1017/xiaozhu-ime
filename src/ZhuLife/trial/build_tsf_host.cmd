@echo off
call D:\dev\VS2022\Common7\Tools\VsDevCmd.bat -arch=x64 -no_logo
cd /d "%~dp0..\.work-weasel"
cl /nologo /utf-8 /std:c++17 /EHsc /MT /DUNICODE /D_UNICODE /FIstring ..\trial\probe_tsf_host.cpp
