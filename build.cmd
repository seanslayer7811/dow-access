@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /LD src\dowaccess.cpp /Fobuild\dowaccess.obj /Febuild\dsound.dll /link /DEF:src\dsound.def user32.lib ole32.lib /IMPLIB:build\dsound.lib >build\compile.log 2>&1
if errorlevel 1 (type build\compile.log & exit /b 1)
echo Built build\dsound.dll
