@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\addon\MilSlopEveron.gproj" -World "$MilSlopEveron:Worlds/Testing/MS_IndependentModes.ent" -Port 22130 -ReadyPattern "MS_HOST event=started"
exit /b %ERRORLEVEL%
