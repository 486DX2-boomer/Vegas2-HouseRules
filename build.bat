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
if not exist build mkdir build
cl /nologo /O2 /MT /W4 /EHsc /GS- /DNDEBUG /Fobuild\ /Fdbuild\ src\dllmain.cpp src\util.cpp src\mouse.cpp src\stairs.cpp src\walkstats.cpp ^
   /LD /Febuild\dinput8.dll /link /DEF:src\dinput8.def /SAFESEH:NO user32.lib || exit /b 1
copy /y HouseRules.ini build\ >nul
echo Built build\dinput8.dll
