@echo off
setlocal
cd /d "%~dp0"
if exist "%~dp0TheComplexExpeditionVR_Alpha3j.log" del /q "%~dp0TheComplexExpeditionVR_Alpha3j.log"
if exist "%TEMP%\TheComplexExpeditionVR_Alpha3j.log" copy /y "%TEMP%\TheComplexExpeditionVR_Alpha3j.log" "%~dp0TheComplexExpeditionVR_Alpha3j.log" >nul
if exist "%~dp0Alpha3j_launcher.log" echo Launcher log: %~dp0Alpha3j_launcher.log
if exist "%~dp0TheComplexExpeditionVR_Alpha3j.log" echo Runtime log: %~dp0TheComplexExpeditionVR_Alpha3j.log
if not exist "%TEMP%\TheComplexExpeditionVR_Alpha3j.log" echo No current runtime log. Send Alpha3j_launcher.log anyway.
if exist "%~dp0ComplexVR_Alpha3j_source.bmp" del /q "%~dp0ComplexVR_Alpha3j_source.bmp"
if exist "%TEMP%\ComplexVR_Alpha3j_source.bmp" copy /y "%TEMP%\ComplexVR_Alpha3j_source.bmp" "%~dp0ComplexVR_Alpha3j_source.bmp" >nul
if exist "%~dp0ComplexVR_Alpha3j_source.bmp" echo Source screenshot: %~dp0ComplexVR_Alpha3j_source.bmp
for %%E in (left right) do (
  if exist "%~dp0ComplexVR_Alpha3j_%%E.bmp" del /q "%~dp0ComplexVR_Alpha3j_%%E.bmp"
  if exist "%TEMP%\ComplexVR_Alpha3j_%%E.bmp" copy /y "%TEMP%\ComplexVR_Alpha3j_%%E.bmp" "%~dp0ComplexVR_Alpha3j_%%E.bmp" >nul
)
echo Send both logs and all available F12 BMP files.
pause
