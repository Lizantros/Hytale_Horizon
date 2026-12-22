@echo off
title Hytale Horizon
if not exist "%~dp0horizon\install.ps1" (
    echo Extract the whole zip file first, then open Install.bat in the extracted folder.
    pause
    exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0horizon\install.ps1" %*
set result=%errorlevel%
if not defined HORIZON_NO_PAUSE pause
exit /b %result%
