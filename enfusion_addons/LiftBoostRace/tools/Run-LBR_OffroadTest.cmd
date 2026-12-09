@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\addon\LiftBoostRace.gproj" -World "$LiftBoostRace:Worlds/Testing/LBR_OffroadTest/LBR_OffroadTest.ent" -Port 22144 -ReadyPattern "Starting RPL server" -HostOnly
exit /b %ERRORLEVEL%
