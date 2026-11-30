@echo off
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0tests\Run-BB_Suite.ps1" %*
exit /b %ERRORLEVEL%
