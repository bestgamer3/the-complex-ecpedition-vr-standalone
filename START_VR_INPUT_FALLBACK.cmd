@echo off
setlocal
set "COMPLEXVR_CONTROLLER_SENDINPUT=1"
set "COMPLEXVR_ZERO_DEPTH=0"
set "COMPLEXVR_STEREO=1"
set "COMPLEXVR_HIGH=0"
set "COMPLEXVR_MANUAL=0"
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Setup.ps1" -Action Start
pause
