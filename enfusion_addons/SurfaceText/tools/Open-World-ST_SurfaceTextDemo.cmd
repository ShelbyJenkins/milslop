@echo off
setlocal

"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Open-EnfusionWorld.ps1" -WorldPath "%~dp0..\addon\Worlds\ST_SurfaceTextDemo\ST_SurfaceTextDemo.ent" %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
