@echo off
rem Installs build\dinput8.dll into the game folder. See install.ps1.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
