@echo off
setlocal
set "COMPLEXVR_ZERO_DEPTH=0"
set "COMPLEXVR_STEREO=1"
set "COMPLEXVR_HIGH=0"
set "COMPLEXVR_MANUAL=0"
set "COMPLEXVR_VIEW_SCALE=1.30"
set "COMPLEXVR_VIEW_LIMIT=1.35"
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Setup.ps1" -Action Start
pause
