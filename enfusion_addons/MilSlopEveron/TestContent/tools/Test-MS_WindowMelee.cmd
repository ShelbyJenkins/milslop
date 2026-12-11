@echo off
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\MilSlopTestContent.gproj" -World "$MilSlopTestContent:Worlds/Testing/MS_EnclosedSeatChecks/MS_EnclosedSeatChecks.ent" -Port 22439 -ReadyPattern "MS_WINDOW_MELEE READY" -WindowMeleeValidation -NoSound
exit /b %ERRORLEVEL%
