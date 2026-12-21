@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Run-NS_DedicatedOcean.ps1" -Target RemoteWindows
exit /b %ERRORLEVEL%
