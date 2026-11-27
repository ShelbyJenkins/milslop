@echo off
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0Run-NS-Test.ps1" -Suite Multiplayer %*
exit /b %ERRORLEVEL%
