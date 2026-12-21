@echo off
set ARCH=%~1
if "%ARCH%"=="" set ARCH=x64
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0download-tools.ps1" -Arch %ARCH% %2 %3 %4
echo.
pause
