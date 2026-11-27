@echo off
setlocal

"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\..\tools\Open-EnfusionWorld.ps1" -ProjectPath "%~dp0..\LocalizedLowGravityTestContent.gproj" %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
