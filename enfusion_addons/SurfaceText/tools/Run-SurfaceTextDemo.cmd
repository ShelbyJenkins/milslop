@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\addon\SurfaceText.gproj" -World "$SurfaceText:Worlds/ST_SurfaceTextDemo/ST_SurfaceTextDemo.ent" -Port 22262 -ReadyPattern "WORLD\s+: Frame start"
exit /b %ERRORLEVEL%
