@echo off
setlocal

"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Open-Project-Montique-NetAPI.ps1" %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
