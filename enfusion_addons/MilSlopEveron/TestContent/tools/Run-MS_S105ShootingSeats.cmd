@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\MilSlopTestContent.gproj" -World "$MilSlopTestContent:Worlds/Testing/MS_S105ShootingSeats/MS_S105ShootingSeats.ent" -Port 22134 -ReadyPattern "MS_S105_SHOOTING_TEST READY"
exit /b %ERRORLEVEL%
