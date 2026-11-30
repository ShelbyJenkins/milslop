@echo off
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0Run-NS-SeaStateTrial.ps1" %*
exit /b %ERRORLEVEL%
