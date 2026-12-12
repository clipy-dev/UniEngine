@echo off
rem UniEngine CLI. First run downloads Zig (~100MB) and builds uni.exe automatically.
setlocal
set "UNI_ROOT=%~dp0"
set "UNI_ROOT=%UNI_ROOT:~0,-1%"
powershell -NoProfile -ExecutionPolicy Bypass -File "%UNI_ROOT%\tools\bootstrap\bootstrap.ps1"
if errorlevel 1 exit /b 1
"%UNI_ROOT%\.uni\bin\uni.exe" %*
