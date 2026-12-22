@echo off
rem Builds build\dinput8.dll (32-bit). Run from any prompt; sets up MSVC itself.
setlocal
set "VCVARS=G:\Microsoft\VisualStudio\VC\Auxiliary\Build\vcvars32.bat"
if exist "%VCVARS%" goto havevc
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -property installationPath`) do set "VCVARS=%%i\VC\Auxiliary\Build\vcvars32.bat"
:havevc
call "%VCVARS%" >nul || exit /b 1
cd /d "%~dp0"
if not exist build\minhook mkdir build\minhook
rem MinHook (vendored C library, unmodified)
set "MH=third_party\minhook\src"
cl /nologo /c /O2 /MT /W3 /GS- /DNDEBUG /Fobuild\minhook\ /Ithird_party\minhook\include ^
   %MH%\buffer.c %MH%\hook.c %MH%\trampoline.c %MH%\hde\hde32.c || exit /b 1
rem The mod: main.cpp is the only C++ source file, everything else is header-only.
cl /nologo /std:c++17 /O2 /MT /W4 /EHsc /GS- /DNDEBUG /Fobuild\ /Fdbuild\ /Ithird_party\minhook\include ^
   src\main.cpp build\minhook\*.obj ^
   /LD /Febuild\dinput8.dll /link /DEF:src\dinput8.def /SAFESEH:NO user32.lib || exit /b 1
copy /y HouseRules.ini build\ >nul
echo Built build\dinput8.dll
