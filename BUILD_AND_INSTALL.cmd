@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Setup.ps1" -Action BuildInstall
if errorlevel 1 echo Build or installation failed. See the output above.
pause
