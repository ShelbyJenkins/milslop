@echo off
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\MilSlopTestContent.gproj" -World "$MilSlopTestContent:Worlds/Testing/MS_VanillaShootingSeats/MS_VanillaShootingSeats.ent" -Port 22418 -ReadyPattern "MS_S105_SHOOTING_TEST READY" -S105SeatValidation -NoSound
exit /b %ERRORLEVEL%
