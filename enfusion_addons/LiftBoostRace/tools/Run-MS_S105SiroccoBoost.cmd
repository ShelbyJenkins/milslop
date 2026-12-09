@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\addon\LiftBoostRace.gproj" -World "$LiftBoostRace:Worlds/Testing/MS_S105SiroccoBoost/MS_S105SiroccoBoost.ent" -Port 22142 -ReadyPattern "Starting RPL server" -HostOnly -NoSound
exit /b %ERRORLEVEL%
