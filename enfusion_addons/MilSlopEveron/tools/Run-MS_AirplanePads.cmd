@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\addon\MilSlopEveron.gproj" -World "$MilSlopEveron:Worlds/Testing/MS_AirplanePads/MS_AirplanePads.ent" -Port 22133 -ReadyPattern "MOTORPOOL_PADSPAWN event=ready" -LateJoin
exit /b %ERRORLEVEL%
